pub mod game;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::{ffi::OsStr, os::windows::ffi::OsStrExt, path::PathBuf};

pub fn wide(s: impl AsRef<OsStr>) -> Vec<u16> {
    s.as_ref().encode_wide().chain(Some(0)).collect()
}
pub fn hash(data: &[u8]) -> String {
    format!("{:x}", Sha256::digest(data))
}
pub fn random_code() -> Result<String, String> {
    const ABC: &[u8; 32] = b"ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    let mut bytes = [0u8; 12];
    getrandom::fill(&mut bytes).map_err(|_| "random")?;
    Ok(bytes
        .iter()
        .map(|b| ABC[(*b & 31) as usize] as char)
        .collect())
}
pub fn code(value: &str) -> Option<String> {
    let c = value.trim().replace(['-', ' '], "").to_ascii_uppercase();
    (c.len() == 12
        && c.bytes()
            .all(|b| b"ABCDEFGHJKLMNPQRSTUVWXYZ23456789".contains(&b)))
    .then_some(c)
}

#[derive(Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Request {
    pub mode: String,
    pub invite: String,
    pub game: PathBuf,
    pub binding: bool,
    pub credentials: Vec<String>,
}
impl Request {
    pub fn host(&self) -> bool {
        matches!(self.mode.as_str(), "create" | "host")
    }
    pub fn arguments(&self) -> Result<Vec<String>, String> {
        if self.mode == "remove" {
            return Ok(vec![]);
        }
        if self.credentials.len() != 5
            || self
                .credentials
                .iter()
                .any(|v| v.is_empty() || v.len() > 254 || !v.bytes().all(|b| b.is_ascii_graphic()))
        {
            return Err("config".into());
        }
        let mut args = vec!["--managed".to_string(), self.mode.clone()];
        match self.mode.as_str() {
            "create" | "enter" => {
                let key = code(&self.invite).ok_or("invite")?;
                for purpose in ["lobby", "socket"] {
                    args.push(
                        hash(format!("UltorRelay/v1/{purpose}/{key}").as_bytes())[..32].to_owned(),
                    );
                }
            }
            "host" | "join"
                if self.invite.len() == 32
                    && self.invite.bytes().all(|v| v.is_ascii_hexdigit()) =>
            {
                args.push(self.invite.to_ascii_lowercase())
            }
            _ => return Err("invite".into()),
        }
        Ok(args)
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn invites() {
        assert_eq!(code("abcd-efgh-jklm").unwrap(), "ABCDEFGHJKLM");
        for key in [
            "",
            "123",
            "ABCD-EFGH-IJKL",
            "ABCDEFGHIJKL",
            "ABCD EFГH JKLM",
            "１２３４５６７８９０１２",
        ] {
            assert!(code(key).is_none())
        }
        let mut request = Request {
            mode: "create".into(),
            invite: random_code().unwrap(),
            game: PathBuf::new(),
            binding: false,
            credentials: vec!["dummy".into(); 5],
        };
        let a = request.arguments().unwrap();
        assert_ne!(a[2], a[3]);
        assert!(!a.contains(&request.invite));
        request.mode = "enter".into();
        assert_eq!(a[2..], request.arguments().unwrap()[2..]);
        request.credentials[1].push('\n');
        assert!(request.arguments().is_err());
    }
}
