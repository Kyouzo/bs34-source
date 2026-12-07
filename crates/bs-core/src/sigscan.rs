//! Byte-signature scanning for version-pinned functions.
//!
//! Offsets into `BloodStrike.exe` move on every game build. A pattern such as
//! `48 89 5C 24 ? 57 48 83 EC` survives those rebuilds, so the bridge resolves
//! the Python entry points from the mapped image instead of trusting an RVA.

/// A byte pattern with `?`/`??` wildcards.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Signature {
    bytes: Vec<u8>,
    mask: Vec<bool>,
}

impl Signature {
    /// Parses whitespace-separated hex bytes and wildcards.
    pub fn parse(text: &str) -> Option<Self> {
        let mut bytes = Vec::new();
        let mut mask = Vec::new();
        for token in text.split_whitespace() {
            match token {
                "?" | "??" => {
                    bytes.push(0);
                    mask.push(false);
                }
                _ => {
                    if token.len() != 2 {
                        return None;
                    }
                    bytes.push(u8::from_str_radix(token, 16).ok()?);
                    mask.push(true);
                }
            }
        }
        (!bytes.is_empty()).then_some(Self { bytes, mask })
    }

    pub fn len(&self) -> usize {
        self.bytes.len()
    }

    pub fn is_empty(&self) -> bool {
        self.bytes.is_empty()
    }

    /// True when the pattern matches the start of `haystack`.
    pub fn matches_at(&self, haystack: &[u8]) -> bool {
        if haystack.len() < self.bytes.len() {
            return false;
        }
        self.bytes
            .iter()
            .zip(&self.mask)
            .enumerate()
            .all(|(index, (byte, required))| !required || haystack[index] == *byte)
    }
}

/// Every match of `signature` inside `haystack`, returned as `rva + offset`.
///
/// `limit` bounds the result so a degenerate pattern cannot flood the caller.
pub fn find_all(haystack: &[u8], rva: usize, signature: &Signature, limit: usize) -> Vec<usize> {
    let mut hits = Vec::new();
    if signature.is_empty() || signature.len() > haystack.len() || limit == 0 {
        return hits;
    }

    // Anchor on the first byte when it is concrete; wildcard-led patterns fall
    // back to a positional probe.
    if signature.mask[0] {
        let first = signature.bytes[0];
        let mut offset = 0;
        while offset + signature.len() <= haystack.len() {
            let Some(position) = haystack[offset..].iter().position(|byte| *byte == first) else {
                break;
            };
            let at = offset + position;
            if signature.matches_at(&haystack[at..]) {
                hits.push(rva + at);
                if hits.len() >= limit {
                    break;
                }
            }
            offset = at + 1;
        }
    } else {
        for at in 0..=haystack.len() - signature.len() {
            if signature.matches_at(&haystack[at..]) {
                hits.push(rva + at);
                if hits.len() >= limit {
                    break;
                }
            }
        }
    }
    hits
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_and_matches() {
        let signature = Signature::parse("48 89 5C 24 ? 57").expect("pattern");
        assert_eq!(signature.len(), 6);
        assert!(signature.matches_at(&[0x48, 0x89, 0x5C, 0x24, 0xAA, 0x57]));
        assert!(!signature.matches_at(&[0x48, 0x89, 0x5C, 0x24, 0xAA, 0x58]));
        assert!(!signature.matches_at(&[0x48, 0x89]));
        assert!(Signature::parse("48 8").is_none());
        assert!(Signature::parse("zz").is_none());
        assert!(Signature::parse("").is_none());
    }

    #[test]
    fn finds_offsets_and_respects_limit() {
        let signature = Signature::parse("DE AD ? EF").expect("pattern");
        let haystack = [0x00, 0xDE, 0xAD, 0x01, 0xEF, 0xDE, 0xAD, 0x02, 0xEF];
        let hits = find_all(&haystack, 0x1000, &signature, 8);
        assert_eq!(hits, vec![0x1001, 0x1005]);
        let capped = find_all(&haystack, 0x1000, &signature, 1);
        assert_eq!(capped, vec![0x1001]);
    }

    #[test]
    fn wildcard_lead_scans_every_offset() {
        let signature = Signature::parse("? 90 90").expect("pattern");
        let hits = find_all(&[0x01, 0x90, 0x90, 0x02, 0x90, 0x90], 0, &signature, 8);
        assert_eq!(hits, vec![0, 3]);
    }
}
