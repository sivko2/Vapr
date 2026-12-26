//! Reads WireGuard configuration files (the wg-quick format every provider uses).
//!
//! The file is untrusted input: only the values Vapr needs are read. Commands
//! (PreUp, PostUp, PreDown, PostDown) are never run, only ignored.

use std::net::{IpAddr, Ipv4Addr};

use base64::Engine;
use base64::engine::general_purpose::STANDARD;
use zeroize::Zeroize;

/// Largest configuration file in bytes.
pub const MAX_CONFIG: usize = 64 * 1024;
/// MTU used when the file has none (what wg-quick uses over IPv4 and IPv6).
const DEFAULT_MTU: usize = 1420;
/// Smallest MTU accepted (also in the error text; IPv6 needs 1280, some mobile networks use less over IPv4).
const MIN_MTU: usize = 1200;
/// Largest MTU accepted.
const MAX_MTU: usize = 1500;
/// Largest number of tunnel addresses and DNS servers used (limits of the TCP/IP stack).
const MAX_ADDRESSES: usize = 4;
/// DNS server asked through the tunnel when the file names none.
const FALLBACK_DNS: IpAddr = IpAddr::V4(Ipv4Addr::new(1, 1, 1, 1));

/// Errors used in several places.
pub const TOO_LARGE: &str = "The configuration is empty or too large.";
pub const NOT_WIREGUARD: &str = "This is not a WireGuard configuration.";
const MISSING: &str = "%1 is missing.";

/// Why a file cannot be used. The texts are fixed, because Vapr translates them
/// (CONFIG_ERRORS in src/VpnManager.cpp); %1 stands for the argument.
#[derive(Debug)]
pub struct Error {
    pub text: &'static str,
    pub argument: String,
}

impl Error {
    fn with(text: &'static str, argument: &str) -> Error {
        Error { text, argument: argument.to_owned() }
    }
}

impl From<&'static str> for Error {
    fn from(text: &'static str) -> Error {
        Error::with(text, "")
    }
}

/// Address block, such as 10.2.0.2/32.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Block {
    pub address: IpAddr,
    pub prefix: u8,
}

impl Block {
    /// Parses "address/prefix"; without a prefix the block is one address.
    fn parse(text: &str) -> Option<Block> {
        let (address, prefix) = match text.split_once('/') {
            Some((address, prefix)) => (address.trim(), Some(prefix.trim())),
            None => (text, None),
        };
        let address: IpAddr = address.parse().ok()?;
        let longest = if address.is_ipv4() { 32 } else { 128 };
        let prefix = match prefix {
            Some(prefix) => prefix.parse().ok()?,
            None => longest,
        };

        (prefix <= longest).then_some(Block { address, prefix })
    }

    /// True when the address is inside the block.
    pub fn contains(&self, address: IpAddr) -> bool {
        match (self.address, address) {
            (IpAddr::V4(block), IpAddr::V4(address)) => {
                let mask = u32::MAX.checked_shl(32 - u32::from(self.prefix)).unwrap_or(0);
                u32::from(block) & mask == u32::from(address) & mask
            },
            (IpAddr::V6(block), IpAddr::V6(address)) => {
                let mask = u128::MAX.checked_shl(128 - u32::from(self.prefix)).unwrap_or(0);
                u128::from(block) & mask == u128::from(address) & mask
            },
            _ => false,
        }
    }
}

/// Values of a WireGuard configuration file. The keys are zeroed when dropped.
pub struct Config {
    pub private_key: [u8; 32],
    pub addresses: Vec<Block>,
    pub dns: Vec<IpAddr>,
    pub mtu: usize,
    pub public_key: [u8; 32],
    pub preshared_key: Option<[u8; 32]>,
    pub allowed: Vec<Block>,
    pub endpoint_host: String,
    pub endpoint_port: u16,
    pub keepalive: Option<u16>,
}

impl Drop for Config {
    fn drop(&mut self) {
        self.private_key.zeroize();
        self.preshared_key.zeroize();
    }
}

impl Config {
    /// True when the tunnel carries traffic to the address (AllowedIPs).
    pub fn allows(&self, address: IpAddr) -> bool {
        self.allowed.iter().any(|block| block.contains(address))
    }

    /// True when the tunnel has an address of the same IP version.
    pub fn has_family(&self, ipv4: bool) -> bool {
        self.addresses.iter().any(|block| block.address.is_ipv4() == ipv4)
    }
}

/// Section of the file a line belongs to.
#[derive(PartialEq)]
enum Section {
    None,
    Interface,
    Peer,
}

/// Decodes a WireGuard key (32 bytes, base64).
fn parse_key(name: &str, text: &str) -> Result<[u8; 32], Error> {
    let mut bytes = STANDARD.decode(text).unwrap_or_default();
    let key = <[u8; 32]>::try_from(bytes.as_slice());
    bytes.zeroize();

    match key {
        Ok(key) if key != [0; 32] => Ok(key),
        _ => Err(Error::with("%1 is not a WireGuard key (44 characters ending with =).", name)),
    }
}

/// Splits "host:port" or "[IPv6]:port".
fn parse_endpoint(text: &str) -> Option<(String, u16)> {
    let (host, port) = text.rsplit_once(':')?;
    let port: u16 = port.trim().parse().ok().filter(|port| *port != 0)?;
    let host = host.trim();

    if let Some(inner) = host.strip_prefix('[') {
        let inner = inner.strip_suffix(']')?;
        inner.parse::<std::net::Ipv6Addr>().ok()?;

        return Some((inner.to_owned(), port));
    }

    let valid = !host.is_empty()
        && host.len() <= 253
        && host.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'.' || c == b'-');

    valid.then(|| (host.to_ascii_lowercase(), port))
}

/// Parses a list of address blocks.
fn parse_blocks(text: &str, blocks: &mut Vec<Block>) -> Result<(), Error> {
    for item in text.split(',').map(str::trim).filter(|item| !item.is_empty()) {
        blocks.push(Block::parse(item).ok_or_else(|| Error::with("\"%1\" is not an IP address.", item))?);
    }

    Ok(())
}

/// Reads a configuration file.
pub fn parse(text: &str) -> Result<Config, Error> {
    if text.len() > MAX_CONFIG {
        return Err(TOO_LARGE.into());
    }

    let mut section = Section::None;
    let mut peers = 0;
    let mut private_key = None;
    let mut public_key = None;
    let mut endpoint = None;
    let mut config = Config {
        private_key: [0; 32],
        addresses: Vec::new(),
        dns: Vec::new(),
        mtu: DEFAULT_MTU,
        public_key: [0; 32],
        preshared_key: None,
        allowed: Vec::new(),
        endpoint_host: String::new(),
        endpoint_port: 0,
        keepalive: None,
    };

    for line in text.trim_start_matches('\u{feff}').lines() {
        let line = line.split('#').next().unwrap_or("").trim();

        if line.is_empty() || line.starts_with(';') {
            continue;
        }

        if line.starts_with('[') {
            section = match line.to_ascii_lowercase().as_str() {
                "[interface]" => Section::Interface,
                "[peer]" => {
                    peers += 1;
                    Section::Peer
                },
                _ => return Err(NOT_WIREGUARD.into()),
            };

            continue;
        }

        let Some((name, value)) = line.split_once('=') else {
            return Err(NOT_WIREGUARD.into());
        };
        let (name, value) = (name.trim().to_ascii_lowercase(), value.trim());

        match (&section, name.as_str()) {
            (Section::None, _) => return Err(NOT_WIREGUARD.into()),
            (Section::Interface, "privatekey") => private_key = Some(parse_key("PrivateKey", value)?),
            (Section::Interface, "address") => parse_blocks(value, &mut config.addresses)?,
            // Search domains may stand between the servers: only addresses count
            (Section::Interface, "dns") => {
                config.dns.extend(value.split(',').filter_map(|item| item.trim().parse::<IpAddr>().ok()))
            },
            (Section::Interface, "mtu") => {
                config.mtu = value
                    .parse()
                    .ok()
                    .filter(|mtu| (MIN_MTU..=MAX_MTU).contains(mtu))
                    .ok_or("MTU must be between 1200 and 1500.")?
            },
            (Section::Peer, "publickey") => public_key = Some(parse_key("PublicKey", value)?),
            (Section::Peer, "presharedkey") => config.preshared_key = Some(parse_key("PresharedKey", value)?),
            (Section::Peer, "allowedips") => parse_blocks(value, &mut config.allowed)?,
            (Section::Peer, "endpoint") => {
                endpoint = Some(parse_endpoint(value).ok_or("Endpoint must be a server name or address with a port.")?)
            },
            (Section::Peer, "persistentkeepalive") => {
                config.keepalive = value.parse().ok().filter(|seconds| *seconds != 0)
            },
            // ListenPort, Table, PreUp, PostUp, ... are not used
            _ => {},
        }
    }

    if peers != 1 {
        return Err(if peers == 0 {
            Error::with(MISSING, "[Peer]")
        } else {
            "Only configurations with one server ([Peer]) are supported.".into()
        });
    }

    config.private_key = private_key.ok_or("PrivateKey is missing. Create a key pair at your provider first.")?;
    config.public_key = public_key.ok_or_else(|| Error::with(MISSING, "PublicKey"))?;
    (config.endpoint_host, config.endpoint_port) = endpoint.ok_or_else(|| Error::with(MISSING, "Endpoint"))?;

    if config.addresses.is_empty() {
        return Err(Error::with(MISSING, "Address"));
    }

    if config.allowed.is_empty() {
        return Err(Error::with(MISSING, "AllowedIPs"));
    }

    config.addresses.truncate(MAX_ADDRESSES);

    if config.dns.is_empty() {
        config.dns.push(FALLBACK_DNS);
    }

    // Servers the tunnel cannot reach would only cost time
    let usable: Vec<IpAddr> = config
        .dns
        .iter()
        .copied()
        .filter(|server| config.has_family(server.is_ipv4()) && config.allows(*server))
        .take(MAX_ADDRESSES)
        .collect();

    if usable.is_empty() {
        return Err("The DNS server is not reachable through the tunnel (check Address and AllowedIPs).".into());
    }

    config.dns = usable;

    Ok(config)
}

#[cfg(test)]
mod tests {
    use super::*;

    const KEY: &str = "YAnz5TF+lXXJte14tji3zlMNq+hd2rYUIgJBgB3fBmk=";

    fn sample(interface: &str, peer: &str) -> String {
        format!(
            "[Interface]\nPrivateKey = {KEY}\nAddress = 10.2.0.2/32\n{interface}\n\
             [Peer]\nPublicKey = {KEY}\nAllowedIPs = 0.0.0.0/0, ::/0\nEndpoint = nl1.example.com:51820\n{peer}\n"
        )
    }

    #[test]
    fn reads_a_provider_file() {
        let text = sample("DNS = 10.2.0.1, lan\nMTU = 1380\nPostUp = calc.exe", "PersistentKeepalive = 25");
        let config = parse(&text.replace('\n', "\r\n")).unwrap();
        assert_eq!(config.dns, ["10.2.0.1".parse::<IpAddr>().unwrap()]);
        assert_eq!((config.endpoint_host.as_str(), config.endpoint_port), ("nl1.example.com", 51820));
        assert_eq!((config.mtu, config.keepalive), (1380, Some(25)));
        assert!(config.preshared_key.is_none());
    }

    #[test]
    fn uses_defaults() {
        let config = parse(&sample("", "")).unwrap();
        assert_eq!((config.mtu, config.keepalive), (1420, None));
        assert_eq!(config.dns, [FALLBACK_DNS]);
    }

    #[test]
    fn refuses_bad_files() {
        assert!(parse("").is_err());
        assert!(parse("client\ndev tun\nproto udp\n").is_err());
        assert!(parse(&sample("", "").replace(KEY, "<your key>")).is_err());
        assert!(parse(&sample("", "").replace(":51820", "")).is_err());
        assert!(parse(&sample("", "").replace("10.2.0.2/32", "10.2.0.2/33")).is_err());
        assert!(parse(&sample("MTU = 60000", "")).is_err());
        assert!(parse(&sample("", "[Peer]")).is_err());
        // An IPv6 DNS server is of no use to an IPv4 tunnel
        assert!(parse(&sample("DNS = fd00::1", "")).is_err());
    }

    #[test]
    fn matches_blocks() {
        let half = Block::parse("128.0.0.0/1").unwrap();
        assert!(half.contains("200.1.2.3".parse().unwrap()) && !half.contains("10.0.0.1".parse().unwrap()));
        assert!(Block::parse("0.0.0.0/0").unwrap().contains("1.2.3.4".parse().unwrap()));
        assert!(Block::parse("::/0").unwrap().contains("2001:db8::1".parse().unwrap()));
        assert!(!Block::parse("::/0").unwrap().contains("1.2.3.4".parse().unwrap()));
    }

    #[test]
    fn reads_endpoints() {
        assert_eq!(parse_endpoint("[2001:db8::1]:51820"), Some(("2001:db8::1".into(), 51820)));
        assert_eq!(parse_endpoint("1.2.3.4:0"), None);
        assert_eq!(parse_endpoint("bad host:1"), None);
    }
}
