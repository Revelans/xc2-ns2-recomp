// SPDX-License-Identifier: GPL-3.0-or-later
//! Downloads NVIDIA's Streamline SDK release, verifies it, and keeps only the DLLs and licences the game needs in upscalers/streamline.

use serde::Serialize;
use std::fs;
use std::io::{BufWriter, Read, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Mutex;
use std::time::{Duration, Instant};

/// NVIDIA-RTX/Streamline release v2.14.16 (2026-10-16): the SDK zip, as GitHub lists it.
pub const VERSION: &str = "2.14.16";
const URL: &str = "https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip";
const ZIP: &str = "streamline-sdk-v2.14.16.zip";
const SIZE: u64 = 276_016_170;
const SHA256: &str = "32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b";

/// What is taken from the zip: the DLLs the runtime loads (temporal_dlss.cpp: DLSS, DLSS-G, Reflex, PCL - the same set main.rs checks
/// for frame generation), and the licence texts that come with them. Paths inside the zip; they land flat in upscalers/streamline.
const FILES: [&str; 13] = [
    "bin/x64/sl.interposer.dll",
    "bin/x64/sl.common.dll",
    "bin/x64/sl.dlss.dll",
    "bin/x64/nvngx_dlss.dll",
    "bin/x64/sl.dlss_g.dll",
    "bin/x64/nvngx_dlssg.dll",
    "bin/x64/sl.reflex.dll",
    "bin/x64/sl.pcl.dll",
    "bin/x64/NvLowLatencyVk.dll",
    "bin/x64/nvngx_dlss.license.txt",
    "bin/x64/reflex.license.txt",
    "license.txt",
    "3rd-party-licenses.md",
];
pub(crate) const AGENT: &str = "xc2-launcher";
/// Downloads and the unpacked zip, inside the folder the files go to (removed when done).
const WORK: &str = ".download";

#[derive(Serialize, Clone)]
pub struct DownloadAsset {
    pub name: &'static str,
    pub url: &'static str,
    pub size: u64,
    pub sha256: &'static str,
}

#[derive(Serialize, Clone)]
pub struct DownloadManifest {
    pub kind: &'static str,
    pub version: &'static str,
    pub repo_url: &'static str,
    pub total_bytes: u64,
    pub license: &'static str,
    pub assets: Vec<DownloadAsset>,
}

pub fn manifest() -> DownloadManifest {
    DownloadManifest {
        kind: "dlss",
        version: VERSION,
        repo_url: "https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16",
        total_bytes: SIZE,
        license: "NVIDIA RTX SDKs License + MIT",
        assets: vec![DownloadAsset {
            name: ZIP,
            url: URL,
            size: SIZE,
            sha256: SHA256,
        }],
    }
}

#[derive(Serialize, Clone, Default)]
pub struct Status {
    /// idle, running, done, error
    pub state: String,
    /// download, verify, unpack, install
    pub phase: String,
    pub done: u64,
    pub total: u64,
    pub message: String,
}

#[derive(Default)]
pub struct Shared {
    pub status: Mutex<Status>,
    pub cancel: AtomicBool,
}

/// upscalers/streamline next to the game: the first folder the runtime searches by default.
pub fn dest(game_dir: &Path) -> PathBuf {
    game_dir.join("upscalers").join("streamline")
}

pub(crate) fn sha256_file(path: &Path) -> Result<String, String> {
    use sha2::{Digest, Sha256};
    let mut f = fs::File::open(path).map_err(|e| format!("cannot read {}: {e}", path.display()))?;
    let mut h = Sha256::new();
    let mut buf = vec![0u8; 1 << 20];
    loop {
        let n = f.read(&mut buf).map_err(|e| format!("cannot read {}: {e}", path.display()))?;
        if n == 0 {
            break;
        }
        h.update(&buf[..n]);
    }
    Ok(h.finalize().iter().map(|b| format!("{b:02x}")).collect())
}

pub(crate) fn http_agent(timeout_global: Option<Duration>) -> ureq::Agent {
    let tls = ureq::tls::TlsConfig::builder().provider(ureq::tls::TlsProvider::NativeTls).build();
    let config = ureq::Agent::config_builder()
        .tls_config(tls)
        .timeout_connect(Some(Duration::from_secs(30)))
        .timeout_recv_response(Some(Duration::from_secs(60)))
        .timeout_per_read(Some(Duration::from_secs(60)))
        .timeout_global(timeout_global)
        .user_agent(AGENT)
        .build();
    ureq::Agent::new_with_config(config)
}

/// Downloads `url` to `dest_part` directly in Rust via `ureq`, reporting live byte counts through `on_progress` and aborting cleanly on `cancel`.
pub(crate) fn download_verified<F>(url: &str, dest_part: &Path, dest_final: &Path, expected_size: u64, expected_sha256: &str, cancel: &AtomicBool, mut on_progress: F) -> Result<(), String>
where
    F: FnMut(u64),
{
    let agent = http_agent(None);

    for attempt in 0..4 {
        let _ = fs::remove_file(dest_part);
        if cancel.load(Ordering::SeqCst) {
            return Err("Download cancelled.".into());
        }
        let mut resp = match agent.get(url).call() {
            Ok(r) => r,
            Err(e) => {
                let retry = matches!(e, ureq::Error::StatusCode(408 | 429 | 500..=599) | ureq::Error::Io(_) | ureq::Error::Timeout(_) | ureq::Error::Protocol(_));
                if !retry || attempt == 3 {
                    return Err(format!("The download failed: {e}"));
                }
                std::thread::sleep(Duration::from_millis(500));
                continue;
            }
        };
        let mut writer = BufWriter::new(fs::File::create(dest_part).map_err(|e| format!("cannot create {}: {e}", dest_part.display()))?);
        let mut reader = resp.body_mut().as_reader();
        let (mut buf, mut got, mut last_emit, mut read_err) = ([0u8; 64 * 1024], 0u64, Instant::now(), None);
        loop {
            if cancel.load(Ordering::SeqCst) {
                drop(writer);
                let _ = fs::remove_file(dest_part);
                return Err("Download cancelled.".into());
            }
            match reader.read(&mut buf) {
                Ok(0) => break,
                Ok(n) => {
                    writer.write_all(&buf[..n]).map_err(|e| {
                        let _ = fs::remove_file(dest_part);
                        format!("cannot write {}: {e}", dest_part.display())
                    })?;
                    got += n as u64;
                    if last_emit.elapsed() >= Duration::from_millis(150) {
                        on_progress(got);
                        last_emit = Instant::now();
                    }
                }
                Err(e) => {
                    read_err = Some(format!("The download failed: {e}"));
                    break;
                }
            }
        }
        if let Some(err) = read_err {
            drop(writer);
            let _ = fs::remove_file(dest_part);
            if attempt == 3 {
                return Err(err);
            }
            std::thread::sleep(Duration::from_millis(500));
            continue;
        }
        writer.flush().map_err(|e| format!("cannot flush {}: {e}", dest_part.display()))?;
        on_progress(got);
        break;
    }

    let size = fs::metadata(dest_part).map(|m| m.len()).unwrap_or(0);
    if expected_size > 0 && size != expected_size {
        let _ = fs::remove_file(dest_part);
        return Err(format!("The download has {size} bytes, expected {expected_size}. Try again."));
    }
    let got = sha256_file(dest_part)?;
    if got != expected_sha256 {
        let _ = fs::remove_file(dest_part);
        return Err(format!("The download is damaged (SHA-256 {got}, expected {expected_sha256}). Try again."));
    }
    fs::rename(dest_part, dest_final).map_err(|e| format!("cannot rename {}: {e}", dest_part.display()))?;
    Ok(())
}

pub struct Run<'a> {
    pub shared: &'a Shared,
    pub game_dir: PathBuf,
}

impl Run<'_> {
    fn set(&self, phase: &str, done: u64, total: u64, message: &str) {
        let mut st = self.shared.status.lock().unwrap();
        st.state = "running".into();
        st.phase = phase.into();
        st.done = done;
        st.total = total;
        st.message = message.into();
    }

    fn cancelled(&self) -> Result<(), String> {
        if self.shared.cancel.load(Ordering::SeqCst) { Err("Download cancelled.".into()) } else { Ok(()) }
    }

    pub fn run(&self) -> Result<Status, String> {
        let dest = dest(&self.game_dir);
        let work = dest.join(WORK);
        fs::create_dir_all(&work).map_err(|e| format!("cannot create {}: {e}", work.display()))?;
        let result = self.download(&work).and_then(|zip| {
            self.cancelled()?;
            self.unpack(&zip, &work.join("stage"))?;
            self.cancelled()?;
            self.set("install", 0, 0, "Installing");
            for f in FILES {
                let name = Path::new(f).file_name().unwrap();
                let from = work.join("stage").join(f);
                fs::copy(&from, dest.join(name)).map_err(|e| format!("cannot copy {} to {}: {e}", from.display(), dest.display()))?;
            }
            Ok(())
        });
        let _ = fs::remove_dir_all(&work);   // the zip and the unpacked SDK, whatever happened
        result?;
        Ok(Status {
            state: "done".into(),
            phase: "done".into(),
            message: format!("NVIDIA Streamline {VERSION} is installed in {}.", dest.display()),
            ..Default::default()
        })
    }

    fn download(&self, work: &Path) -> Result<PathBuf, String> {
        let zip = work.join(ZIP);
        let part = work.join(format!("{ZIP}.part"));
        let mb = |b: u64| b as f64 / (1024.0 * 1024.0);
        download_verified(URL, &part, &zip, SIZE, SHA256, &self.shared.cancel, |got| {
            self.set("download", got, SIZE, &format!("Downloading NVIDIA Streamline {VERSION} ({:.0} of {:.0} MiB)", mb(got), mb(SIZE)));
        })?;
        self.set("verify", SIZE, SIZE, "Checking the download");
        Ok(zip)
    }

    /// Unpacks only FILES from the zip into `stage`.
    fn unpack(&self, zip: &Path, stage: &Path) -> Result<(), String> {
        self.set("unpack", 0, 0, "Unpacking");
        crate::mod_import::extract_zip_entries(zip, stage, Some(&FILES))?;
        for f in FILES {
            if !stage.join(f).is_file() {
                return Err(format!("Unpacking failed ({f} is missing)."));
            }
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use sha2::{Digest, Sha256};
    use std::io::Write;
    use std::net::TcpListener;

    fn serve_once(status: &str, body: Vec<u8>) -> String {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let status = status.to_string();
        std::thread::spawn(move || {
            if let Ok((mut s, _)) = listener.accept() {
                let _ = s.read(&mut [0u8; 512]);
                let head = format!("HTTP/1.1 {status}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", body.len());
                let _ = s.write_all(head.as_bytes()).and_then(|_| s.write_all(&body));
            }
        });
        format!("http://{addr}/asset")
    }

    #[test]
    fn manifest_uses_official_url_and_sha256() {
        let m = manifest();
        assert_eq!(m.assets.len(), 1);
        assert!(m.assets[0].url.starts_with("https://github.com/NVIDIA-RTX/Streamline/releases/"));
        assert_eq!(m.assets[0].size, m.total_bytes);
        assert_eq!(m.assets[0].sha256.len(), 64);
        assert!(m.assets[0].sha256.chars().all(|c| c.is_ascii_hexdigit() && !c.is_ascii_uppercase()));
    }

    #[test]
    fn download_verified_checks_progress_errors_and_cancel() {
        let dir = std::env::temp_dir().join(format!("xc2-dl-test-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        let (part, out, cancel) = (dir.join("a.part"), dir.join("a.bin"), AtomicBool::new(false));
        assert_eq!(http_agent(None).config().tls_config().provider(), ureq::tls::TlsProvider::NativeTls);
        let payload = b"hello-streamline".to_vec();
        let hex: String = Sha256::digest(&payload).iter().map(|b| format!("{b:02x}")).collect();

        let mut seen = Vec::new();
        download_verified(&serve_once("200 OK", payload.clone()), &part, &out, payload.len() as u64, &hex, &cancel, |n| seen.push(n)).unwrap();
        assert_eq!(fs::read(&out).unwrap(), payload);
        assert_eq!(seen.last().copied(), Some(payload.len() as u64));

        assert!(download_verified(&serve_once("200 OK", payload.clone()), &part, &out, 999, &hex, &cancel, |_| {}).unwrap_err().contains("expected 999"));
        assert!(download_verified(&serve_once("200 OK", payload.clone()), &part, &out, payload.len() as u64, &"0".repeat(64), &cancel, |_| {}).unwrap_err().contains("damaged"));
        assert!(download_verified(&serve_once("404 Not Found", b"no".to_vec()), &part, &out, 2, &"0".repeat(64), &cancel, |_| {}).unwrap_err().contains("404"));
        cancel.store(true, Ordering::SeqCst);
        assert_eq!(download_verified("http://127.0.0.1:1/x", &part, &out, 1, &"0".repeat(64), &cancel, |_| {}).unwrap_err(), "Download cancelled.");
        let _ = fs::remove_dir_all(&dir);
    }
}
