//! The tunnel: WireGuard (boringtun) below a TCP/IP stack (smoltcp), with a
//! SOCKS5 server on 127.0.0.1 in front. Everything runs in one thread.
//!
//! The SOCKS5 server asks for a user name and password that are new in every
//! run and known to Vapr only, so no other program can use the tunnel. Site
//! names are resolved by the DNS server of the VPN, inside the tunnel. There is
//! no way around the tunnel: without an answer from the VPN server nothing connects.

use std::collections::{HashMap, HashSet, VecDeque};
use std::io::{self, ErrorKind, Read, Write};
use std::net::{IpAddr, Ipv4Addr, Ipv6Addr, Shutdown, SocketAddr};
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, AtomicI64, AtomicU8, AtomicU64, Ordering};
use std::time::{Duration, Instant};

use boringtun::noise::errors::WireGuardError;
use boringtun::noise::{Tunn, TunnResult};
use boringtun::x25519::{PublicKey, StaticSecret};
use mio::net::{TcpListener, TcpStream, UdpSocket};
use mio::{Events, Interest, Poll, Token, Waker};
use smoltcp::iface::{Config as InterfaceConfig, Interface, SocketHandle, SocketSet};
use smoltcp::phy::{self, Device, DeviceCapabilities, Medium};
use smoltcp::socket::{dns, tcp};
use smoltcp::time::{Duration as NetDuration, Instant as NetInstant};
use smoltcp::wire::{DnsQueryType, HardwareAddress, IpAddress, IpCidr};
use zeroize::Zeroizing;

use crate::config::Config;

/// Poll tokens of the fixed sources; connections follow.
const TOKEN_WAKER: Token = Token(0);
const TOKEN_UDP: Token = Token(1);
const TOKEN_LISTENER: Token = Token(2);
const FIRST_CONNECTION: usize = 3;

/// Largest UDP datagram handled.
const MAX_DATAGRAM: usize = 65536;
/// Datagrams read before the other work gets its turn.
const UDP_BATCH: usize = 512;
/// Packets the TCP/IP stack may queue before they are encrypted.
const TRANSMIT_QUEUE: usize = 256;
/// Receive buffer of the UDP socket (the Windows default loses packets at high speed).
const UDP_BUFFER: usize = 4 * 1024 * 1024;
/// Receive window of one connection: sets the speed over long distances.
const TCP_RECEIVE: usize = 512 * 1024;
/// Send buffer of one connection.
const TCP_SEND: usize = 128 * 1024;
/// Most connections at a time.
const MAX_CONNECTIONS: usize = 512;
/// WireGuard's timers are checked this often.
const TICK: Duration = Duration::from_millis(100);
/// Time allowed for the SOCKS5 greeting and request.
const REQUEST_TIME: Duration = Duration::from_secs(10);
/// Time allowed for the name lookup and for reaching one address.
const CONNECT_TIME: Duration = Duration::from_secs(15);
/// A connection whose server stops answering ends after this time.
const DEAD_TIME: NetDuration = NetDuration::from_secs(60);
/// Interval of the TCP keep-alive packets.
const KEEP_ALIVE: NetDuration = NetDuration::from_secs(25);
/// Time a closed connection gets to say goodbye.
const LINGER: Duration = Duration::from_secs(5);
/// Time a server may be silent on a connection the browser has already ended.
const HALF_CLOSED: Duration = Duration::from_secs(30);
/// Looked up names are kept this long, in memory only.
const DNS_CACHE_TIME: Duration = Duration::from_secs(60);
/// Without an answer for this long the VPN server counts as not answering.
const HANDSHAKE_PATIENCE: Duration = Duration::from_secs(10);
/// A living peer answers data within 10 seconds, if only with an empty packet (WireGuard's
/// passive keep-alive). After this time without any packet it counts as not answering.
const ANSWER_TIME: Duration = Duration::from_secs(15);
/// WireGuard sessions end after 180 seconds; a used tunnel renews them after 120.
const SESSION_TIME: Duration = Duration::from_secs(185);

/// SOCKS5 replies.
const REPLY_OK: u8 = 0;
const REPLY_NOT_ALLOWED: u8 = 2;
const REPLY_HOST_UNREACHABLE: u8 = 4;
const REPLY_COMMAND: u8 = 7;
const REPLY_ADDRESS_TYPE: u8 = 8;

/// State of the tunnel (the values are part of the C interface).
pub const STATE_CONNECTING: u8 = 0;
pub const STATE_CONNECTED: u8 = 1;
pub const STATE_NO_ANSWER: u8 = 2;
pub const STATE_STOPPED: u8 = 3;

/// Values shared with the thread of the caller.
pub struct Shared {
    pub stop: AtomicBool,
    pub state: AtomicU8,
    pub received: AtomicU64,
    pub sent: AtomicU64,
    /// Seconds since the last handshake, -1 without one.
    pub handshake_age: AtomicI64,
}

impl Shared {
    pub fn new() -> Shared {
        Shared {
            stop: AtomicBool::new(false),
            state: AtomicU8::new(STATE_CONNECTING),
            received: AtomicU64::new(0),
            sent: AtomicU64::new(0),
            handshake_age: AtomicI64::new(-1),
        }
    }
}

/// Network card of the TCP/IP stack: two packet queues.
struct PacketQueues {
    received: VecDeque<Vec<u8>>,
    outgoing: VecDeque<Vec<u8>>,
    mtu: usize,
}

struct ReceiveToken(Vec<u8>);
struct TransmitToken<'a>(&'a mut VecDeque<Vec<u8>>);

impl phy::RxToken for ReceiveToken {
    fn consume<R, F: FnOnce(&[u8]) -> R>(self, f: F) -> R {
        f(&self.0)
    }
}

impl phy::TxToken for TransmitToken<'_> {
    fn consume<R, F: FnOnce(&mut [u8]) -> R>(self, len: usize, f: F) -> R {
        let mut packet = vec![0; len];
        let result = f(&mut packet);
        self.0.push_back(packet);

        result
    }
}

impl Device for PacketQueues {
    type RxToken<'a> = ReceiveToken;
    type TxToken<'a> = TransmitToken<'a>;

    fn receive(&mut self, _timestamp: NetInstant) -> Option<(ReceiveToken, TransmitToken<'_>)> {
        if self.outgoing.len() >= TRANSMIT_QUEUE {
            return None;
        }

        let packet = self.received.pop_front()?;

        Some((ReceiveToken(packet), TransmitToken(&mut self.outgoing)))
    }

    fn transmit(&mut self, _timestamp: NetInstant) -> Option<TransmitToken<'_>> {
        (self.outgoing.len() < TRANSMIT_QUEUE).then_some(TransmitToken(&mut self.outgoing))
    }

    fn capabilities(&self) -> DeviceCapabilities {
        let mut capabilities = DeviceCapabilities::default();
        capabilities.medium = Medium::Ip;
        capabilities.max_transmission_unit = self.mtu;

        capabilities
    }
}

/// TCP socket inside the tunnel. The stack forgets the port when a socket closes, so it is kept here.
#[derive(Clone, Copy)]
struct Link {
    handle: SocketHandle,
    port: u16,
}

/// Progress of one SOCKS5 connection.
enum Phase {
    Greeting,
    Login,
    Request,
    /// Name lookup: the running query and whether it asks for IPv4 addresses.
    Resolving { name: String, port: u16, query: dns::QueryHandle, ipv4: bool },
    Connecting,
    Relaying,
    /// A refusal was written; the connection ends once it is out.
    Refused,
}

/// One connection of the browser.
struct Connection {
    stream: TcpStream,
    phase: Phase,
    deadline: Instant,
    /// Bytes of the browser that are not used yet.
    input: Vec<u8>,
    /// Bytes for the browser that could not be written yet.
    output: Vec<u8>,
    readable: bool,
    writable: bool,
    /// The browser sends nothing more.
    client_done: bool,
    /// The server sends nothing more.
    server_done: bool,
    link: Option<Link>,
    /// Addresses that were not tried yet.
    addresses: VecDeque<IpAddr>,
    port: u16,
}

/// What happens to a connection after it was served.
#[derive(PartialEq)]
enum Fate {
    Keep,
    /// Ended normally: the socket may still deliver its last bytes.
    Finish,
    /// Failed: the server is told with a reset.
    Abort,
}

/// Name lookup result kept in memory.
struct CachedName {
    addresses: Vec<IpAddr>,
    expires: Instant,
}

/// The parts of the TCP/IP stack that connections use.
struct Network {
    interface: Interface,
    device: PacketQueues,
    sockets: SocketSet<'static>,
    dns: SocketHandle,
    next_port: u16,
    used_ports: HashSet<u16>,
    names: HashMap<String, CachedName>,
}

/// The tunnel with everything its thread needs.
pub struct Tunnel {
    config: Config,
    endpoint: SocketAddr,
    login: Zeroizing<Vec<u8>>,
    shared: Arc<Shared>,
    poll: Poll,
    udp: UdpSocket,
    listener: TcpListener,
    wireguard: Tunn,
    network: Network,
    connections: HashMap<usize, Connection>,
    closing: Vec<(Link, Instant)>,
    next_token: usize,
    started: Instant,
    /// Time of the first data packet the VPN server has not answered yet.
    unanswered: Option<Instant>,
    buffer: Vec<u8>,
    datagram: Vec<u8>,
}

/// Random bytes of the operating system.
fn random<const N: usize>() -> io::Result<[u8; N]> {
    let mut bytes = [0; N];
    getrandom::fill(&mut bytes).map_err(|error| io::Error::other(error.to_string()))?;

    Ok(bytes)
}

/// True for addresses that must never be connected to: a name that resolves to
/// one of them tries to reach the local computer (DNS rebinding).
fn is_forbidden(address: IpAddr) -> bool {
    let address = address.to_canonical();

    address.is_loopback()
        || address.is_unspecified()
        || address.is_multicast()
        || address == IpAddr::V4(Ipv4Addr::BROADCAST)
}

/// Compares without telling through the time taken where the difference is.
fn same_bytes(left: &[u8], right: &[u8]) -> bool {
    left.len() == right.len() && left.iter().zip(right).fold(0, |all, (a, b)| all | (a ^ b)) == 0
}

/// True when the error only means "not now".
fn is_retry(error: &io::Error) -> bool {
    matches!(error.kind(), ErrorKind::WouldBlock | ErrorKind::Interrupted)
}

/// SOCKS5 reply without a bound address.
fn reply(code: u8) -> [u8; 10] {
    [5, code, 0, 1, 0, 0, 0, 0, 0, 0]
}

impl Network {
    fn new(config: &Config) -> io::Result<Network> {
        let mut device = PacketQueues { received: VecDeque::new(), outgoing: VecDeque::new(), mtu: config.mtu };
        let mut settings = InterfaceConfig::new(HardwareAddress::Ip);
        settings.random_seed = u64::from_le_bytes(random()?);
        let mut interface = Interface::new(settings, &mut device, NetInstant::now());

        interface.update_ip_addrs(|addresses| {
            for block in &config.addresses {
                let _ = addresses.push(IpCidr::new(block.address.into(), block.prefix));
            }
        });

        // A tunnel has no gateway: its own address stands for "send it into the tunnel"
        for block in &config.addresses {
            match block.address {
                IpAddr::V4(address) => {
                    let _ = interface.routes_mut().add_default_ipv4_route(address);
                },
                IpAddr::V6(address) => {
                    let _ = interface.routes_mut().add_default_ipv6_route(address);
                },
            }
        }

        let servers: Vec<IpAddress> = config.dns.iter().map(|server| (*server).into()).collect();
        let mut sockets = SocketSet::new(Vec::new());
        let dns = sockets.add(dns::Socket::new(&servers, Vec::new()));

        Ok(Network {
            interface,
            device,
            sockets,
            dns,
            next_port: u16::from_le_bytes(random()?),
            used_ports: HashSet::new(),
            names: HashMap::new(),
        })
    }

    /// Starts a name lookup.
    fn start_query(&mut self, name: &str, ipv4: bool) -> Option<dns::QueryHandle> {
        let kind = if ipv4 { DnsQueryType::A } else { DnsQueryType::Aaaa };

        self.sockets.get_mut::<dns::Socket>(self.dns).start_query(self.interface.context(), name, kind).ok()
    }

    /// Opens a TCP connection through the tunnel.
    fn connect(&mut self, address: IpAddr, port: u16) -> Option<Link> {
        let mut socket = tcp::Socket::new(
            tcp::SocketBuffer::new(vec![0; TCP_RECEIVE]),
            tcp::SocketBuffer::new(vec![0; TCP_SEND]),
        );
        socket.set_congestion_control(tcp::CongestionControl::Cubic);
        socket.set_nagle_enabled(false);
        socket.set_timeout(Some(DEAD_TIME));
        socket.set_keep_alive(Some(KEEP_ALIVE));

        // Ports 49152 to 65535
        let local = loop {
            self.next_port = self.next_port.wrapping_add(1) | 0xC000;

            if self.used_ports.insert(self.next_port) {
                break self.next_port;
            }
        };
        let remote = (IpAddress::from(address), port);

        if socket.connect(self.interface.context(), remote, local).is_err() {
            self.used_ports.remove(&local);

            return None;
        }

        Some(Link { handle: self.sockets.add(socket), port: local })
    }

    /// Removes a TCP socket and frees its port.
    fn remove(&mut self, link: Link) {
        self.used_ports.remove(&link.port);
        self.sockets.remove(link.handle);
    }
}

impl Connection {
    fn new(stream: TcpStream) -> Connection {
        Connection {
            stream,
            phase: Phase::Greeting,
            deadline: Instant::now() + REQUEST_TIME,
            input: Vec::new(),
            output: Vec::new(),
            readable: true,
            writable: true,
            client_done: false,
            server_done: false,
            link: None,
            addresses: VecDeque::new(),
            port: 0,
        }
    }

    /// Writes the waiting bytes to the browser. Returns false when it is gone.
    fn flush(&mut self) -> bool {
        while self.writable && !self.output.is_empty() {
            match self.stream.write(&self.output) {
                Ok(0) => return false,
                Ok(count) => drop(self.output.drain(..count)),
                Err(error) if is_retry(&error) => self.writable = false,
                Err(_) => return false,
            }
        }

        true
    }

    /// Reads the SOCKS5 messages of the browser. Returns false when it is gone.
    fn fill(&mut self) -> bool {
        let mut chunk = [0; 1024];

        // The longest message has 513 bytes; the rest stays in the socket until the relay runs
        while self.readable && self.input.len() < chunk.len() {
            match self.stream.read(&mut chunk) {
                Ok(0) => return false,
                Ok(count) => self.input.extend_from_slice(&chunk[..count]),
                Err(error) if is_retry(&error) => self.readable = false,
                Err(_) => return false,
            }
        }

        true
    }

    /// Tells the browser why the connection failed.
    fn refuse(&mut self, code: u8) {
        self.output.extend_from_slice(&reply(code));
        self.phase = Phase::Refused;
        self.deadline = Instant::now() + LINGER;
    }

    /// Connects to the next address of the server, or gives up.
    fn connect_next(&mut self, config: &Config, network: &mut Network) {
        let mut code = REPLY_HOST_UNREACHABLE;

        while let Some(address) = self.addresses.pop_front() {
            if is_forbidden(address) || !config.allows(address) {
                code = REPLY_NOT_ALLOWED;

                continue;
            }

            if !config.has_family(address.is_ipv4()) {
                continue;
            }

            if let Some(link) = network.connect(address, self.port) {
                self.link = Some(link);
                self.phase = Phase::Connecting;
                self.deadline = Instant::now() + CONNECT_TIME;

                return;
            }
        }

        self.refuse(code);
    }

    /// Looks up the name, first for the IP version the tunnel prefers.
    fn resolve(&mut self, name: String, port: u16, ipv4: bool, config: &Config, network: &mut Network) {
        self.port = port;

        if let Some(known) = network.names.get(&name).filter(|known| known.expires > Instant::now()) {
            self.addresses = known.addresses.iter().copied().collect();
            self.connect_next(config, network);

            return;
        }

        match network.start_query(&name, ipv4) {
            Some(query) => {
                self.phase = Phase::Resolving { name, port, query, ipv4 };
                self.deadline = Instant::now() + CONNECT_TIME;
            },
            None => self.refuse(REPLY_HOST_UNREACHABLE),
        }
    }

    /// Handles the next SOCKS5 message. Returns None when more bytes are needed.
    fn negotiate(&mut self, login: &[u8], config: &Config, network: &mut Network) -> Option<()> {
        match self.phase {
            Phase::Greeting => {
                let count = usize::from(*self.input.get(1)?);
                let methods = self.input.get(2..2 + count)?;

                // Only user name and password (2) is accepted
                if self.input[0] != 5 || !methods.contains(&2) {
                    self.output.extend_from_slice(&[5, 0xFF]);
                    self.phase = Phase::Refused;

                    return Some(());
                }

                self.input.drain(..2 + count);
                self.output.extend_from_slice(&[5, 2]);
                self.phase = Phase::Login;
            },

            Phase::Login => {
                let user = usize::from(*self.input.get(1)?);
                let password = usize::from(*self.input.get(2 + user)?);
                let message = self.input.get(..3 + user + password)?;
                let accepted = same_bytes(message, login);
                self.input.drain(..3 + user + password);
                self.output.extend_from_slice(&[1, u8::from(!accepted)]);
                self.phase = if accepted { Phase::Request } else { Phase::Refused };
            },

            Phase::Request => {
                let head: [u8; 5] = self.input.get(..5)?.try_into().ok()?;
                let address_length = match head[3] {
                    1 => 4,
                    3 => 1 + usize::from(head[4]),
                    4 => 16,
                    _ => {
                        self.refuse(REPLY_ADDRESS_TYPE);

                        return Some(());
                    },
                };
                let message: Vec<u8> = self.input.get(..4 + address_length + 2)?.to_vec();
                self.input.drain(..message.len());
                let address = &message[4..4 + address_length];
                let port = u16::from_be_bytes([message[message.len() - 2], message[message.len() - 1]]);

                if head[0] != 5 || head[1] != 1 || port == 0 {
                    self.refuse(REPLY_COMMAND);

                    return Some(());
                }

                self.port = port;

                if head[3] == 3 {
                    let name = String::from_utf8_lossy(&address[1..]).to_ascii_lowercase();
                    self.resolve(name, port, config.has_family(true), config, network);
                } else {
                    let address = match <[u8; 4]>::try_from(address) {
                        Ok(bytes) => IpAddr::from(bytes),
                        Err(_) => IpAddr::V6(Ipv6Addr::from(<[u8; 16]>::try_from(address).ok()?)),
                    };
                    self.addresses = VecDeque::from([address]);
                    self.connect_next(config, network);
                }
            },

            _ => return None,
        }

        Some(())
    }

    /// Looks for the answer of a running name lookup.
    fn check_lookup(&mut self, config: &Config, network: &mut Network) {
        let Phase::Resolving { name, port, query, ipv4 } = &self.phase else {
            return;
        };
        let (name, port, query, ipv4) = (name.clone(), *port, *query, *ipv4);

        match network.sockets.get_mut::<dns::Socket>(network.dns).get_query_result(query) {
            Err(dns::GetQueryResultError::Pending) => {
                if Instant::now() > self.deadline {
                    network.sockets.get_mut::<dns::Socket>(network.dns).cancel_query(query);
                    self.refuse(REPLY_HOST_UNREACHABLE);
                }
            },
            Ok(addresses) if !addresses.is_empty() => {
                let addresses: Vec<IpAddr> = addresses.iter().map(|address| IpAddr::from(*address)).collect();
                self.addresses = addresses.iter().copied().collect();
                network.names.insert(name, CachedName { addresses, expires: Instant::now() + DNS_CACHE_TIME });
                self.connect_next(config, network);
            },
            // No IPv4 address: the site may have IPv6 only
            _ if ipv4 && config.has_family(false) => self.resolve(name, port, false, config, network),
            _ => self.refuse(REPLY_HOST_UNREACHABLE),
        }
    }

    /// Relays bytes in both directions.
    fn relay(&mut self, socket: &mut tcp::Socket) -> Fate {
        // Browser to server: first what came together with the SOCKS5 request
        while !self.input.is_empty() && socket.can_send() {
            match socket.send_slice(&self.input) {
                Ok(count) => drop(self.input.drain(..count)),
                Err(_) => return Fate::Abort,
            }
        }

        while self.input.is_empty() && self.readable && !self.client_done && socket.can_send() {
            let stream = &mut self.stream;
            let result = socket.send(|buffer| match stream.read(buffer) {
                Ok(count) => (count, Ok(count)),
                Err(error) => (0, Err(error)),
            });

            match result {
                Ok(Ok(0)) => {
                    self.client_done = true;
                    self.deadline = Instant::now() + HALF_CLOSED;
                    socket.close();
                },
                Ok(Ok(_)) => {},
                Ok(Err(error)) if is_retry(&error) => self.readable = false,
                _ => return Fate::Abort,
            }
        }

        // Server to browser
        while self.output.is_empty() && self.writable && socket.can_recv() {
            let stream = &mut self.stream;
            let result = socket.recv(|buffer| match stream.write(buffer) {
                Ok(count) => (count, Ok(count)),
                Err(error) => (0, Err(error)),
            });

            match result {
                // Only a silent server runs into the limit, not a long transfer
                Ok(Ok(count)) if count > 0 => {
                    if self.client_done {
                        self.deadline = Instant::now() + HALF_CLOSED;
                    }
                },
                Ok(Err(error)) if is_retry(&error) => self.writable = false,
                _ => return Fate::Abort,
            }
        }

        if !self.server_done && self.output.is_empty() && !socket.can_recv() && !socket.may_recv() {
            // A reset or a dead connection is passed on as such, not as a normal end
            if socket.state() == tcp::State::Closed && !self.client_done {
                return Fate::Abort;
            }

            self.server_done = true;
            let _ = self.stream.shutdown(Shutdown::Write);
        }

        if self.client_done && self.server_done {
            Fate::Finish
        } else if self.client_done && Instant::now() > self.deadline {
            Fate::Abort
        } else {
            Fate::Keep
        }
    }

    /// Does everything that is possible for the connection right now.
    fn serve(&mut self, login: &[u8], config: &Config, network: &mut Network) -> Fate {
        let now = Instant::now();

        if matches!(self.phase, Phase::Greeting | Phase::Login | Phase::Request) {
            if !self.fill() || now > self.deadline {
                return Fate::Abort;
            }

            while self.negotiate(login, config, network).is_some() {}
        }

        self.check_lookup(config, network);

        if let (Phase::Connecting, Some(link)) = (&self.phase, self.link) {
            let socket = network.sockets.get_mut::<tcp::Socket>(link.handle);

            if socket.may_send() {
                self.output.extend_from_slice(&reply(REPLY_OK));
                self.phase = Phase::Relaying;
            } else if socket.state() == tcp::State::Closed || now > self.deadline {
                network.remove(link);
                self.link = None;
                self.connect_next(config, network);
            }
        }

        if !self.flush() {
            return Fate::Abort;
        }

        match (&self.phase, self.link) {
            (Phase::Relaying, Some(link)) => self.relay(network.sockets.get_mut::<tcp::Socket>(link.handle)),
            (Phase::Refused, _) if self.output.is_empty() => {
                let _ = self.stream.shutdown(Shutdown::Write);

                Fate::Finish
            },
            (Phase::Refused, _) if now > self.deadline => Fate::Abort,
            _ => Fate::Keep,
        }
    }
}

impl Tunnel {
    /// Opens the sockets. Returns the tunnel, the port of its SOCKS5 server and the waker that stops it.
    pub fn new(
        config: Config,
        endpoint: IpAddr,
        user: &str,
        password: &str,
        shared: Arc<Shared>,
    ) -> io::Result<(Tunnel, u16, Waker)> {
        if user.is_empty() || password.is_empty() || user.len() > 255 || password.len() > 255 {
            return Err(io::Error::other("invalid login"));
        }

        // The login message a client has to send (RFC 1929)
        let mut login = Zeroizing::new(vec![1, user.len() as u8]);
        login.extend_from_slice(user.as_bytes());
        login.push(password.len() as u8);
        login.extend_from_slice(password.as_bytes());

        let endpoint = SocketAddr::new(endpoint, config.endpoint_port);
        let any: IpAddr = if endpoint.is_ipv4() { Ipv4Addr::UNSPECIFIED.into() } else { Ipv6Addr::UNSPECIFIED.into() };
        let socket = socket2::Socket::new(socket2::Domain::for_address(endpoint), socket2::Type::DGRAM, None)?;
        let _ = socket.set_recv_buffer_size(UDP_BUFFER);
        let _ = socket.set_send_buffer_size(UDP_BUFFER);
        socket.set_nonblocking(true)?;
        socket.bind(&SocketAddr::new(any, 0).into())?;

        let poll = Poll::new()?;
        let waker = Waker::new(poll.registry(), TOKEN_WAKER)?;
        let mut udp = UdpSocket::from_std(socket.into());
        let mut listener = TcpListener::bind((Ipv4Addr::LOCALHOST, 0).into())?;
        let port = listener.local_addr()?.port();
        poll.registry().register(&mut udp, TOKEN_UDP, Interest::READABLE)?;
        poll.registry().register(&mut listener, TOKEN_LISTENER, Interest::READABLE)?;

        let wireguard = Tunn::new(
            StaticSecret::from(config.private_key),
            PublicKey::from(config.public_key),
            config.preshared_key,
            config.keepalive,
            u32::from_le_bytes(random()?) >> 8,
            None,
        );
        let network = Network::new(&config)?;

        let tunnel = Tunnel {
            config,
            endpoint,
            login,
            shared,
            poll,
            udp,
            listener,
            wireguard,
            network,
            connections: HashMap::new(),
            closing: Vec::new(),
            next_token: FIRST_CONNECTION,
            started: Instant::now(),
            unanswered: None,
            buffer: vec![0; MAX_DATAGRAM + 256],
            datagram: vec![0; MAX_DATAGRAM],
        };

        Ok((tunnel, port, waker))
    }

    /// Runs the tunnel until it is stopped.
    pub fn run(mut self) -> io::Result<()> {
        let mut events = Events::with_capacity(256);
        let mut next_tick = Instant::now();
        let mut udp_readable = true;
        self.start_handshake();

        while !self.shared.stop.load(Ordering::Acquire) {
            let timeout = if udp_readable {
                Duration::ZERO
            } else {
                let stack = self.network.interface.poll_delay(NetInstant::now(), &self.network.sockets);
                let tick = next_tick.saturating_duration_since(Instant::now());
                stack.map_or(tick, |delay| tick.min(delay.into()))
            };

            // A sleep shorter than the clock of Windows would become a busy loop
            let timeout = if timeout.is_zero() { timeout } else { timeout.max(Duration::from_millis(1)) };

            match self.poll.poll(&mut events, Some(timeout)) {
                Err(error) if error.kind() != ErrorKind::Interrupted => return Err(error),
                _ => {},
            }

            for event in &events {
                match event.token() {
                    TOKEN_WAKER => {},
                    TOKEN_UDP => udp_readable = true,
                    TOKEN_LISTENER => self.accept()?,
                    Token(token) => {
                        if let Some(connection) = self.connections.get_mut(&token) {
                            connection.readable |= event.is_readable() || event.is_read_closed() || event.is_error();
                            connection.writable |= event.is_writable() || event.is_write_closed() || event.is_error();
                        }
                    },
                }
            }

            if udp_readable {
                udp_readable = self.receive();
            }

            if Instant::now() >= next_tick {
                next_tick = Instant::now() + TICK;
                self.tick();
            }

            self.run_stack();
            self.serve_connections();
            self.run_stack();
            self.remove_closed();
        }

        Ok(())
    }

    /// Accepts the waiting connections of the browser.
    fn accept(&mut self) -> io::Result<()> {
        loop {
            match self.listener.accept() {
                Ok((mut stream, _)) => {
                    if self.connections.len() >= MAX_CONNECTIONS {
                        continue;
                    }

                    let token = self.next_token;
                    self.next_token += 1;
                    let _ = stream.set_nodelay(true);
                    self.poll.registry().register(
                        &mut stream,
                        Token(token),
                        Interest::READABLE | Interest::WRITABLE,
                    )?;
                    self.connections.insert(token, Connection::new(stream));
                },
                Err(error) if error.kind() == ErrorKind::WouldBlock => return Ok(()),
                // The browser gave up before it was accepted
                Err(_) => {},
            }
        }
    }

    /// Sends the first message of a WireGuard handshake.
    fn start_handshake(&mut self) {
        if let TunnResult::WriteToNetwork(packet) = self.wireguard.format_handshake_initiation(&mut self.buffer, false) {
            let _ = self.udp.send_to(packet, self.endpoint);
        }
    }

    /// Decrypts the packets of the VPN server. Returns true when more are waiting.
    fn receive(&mut self) -> bool {
        for _ in 0..UDP_BATCH {
            let count = match self.udp.recv_from(&mut self.datagram) {
                Ok((count, sender)) if sender == self.endpoint => count,
                Ok(_) => continue,
                Err(error) if error.kind() == ErrorKind::WouldBlock => return false,
                // Windows reports "port unreachable" of an earlier packet here
                Err(_) => continue,
            };
            let mut result = self.wireguard.decapsulate(None, &self.datagram[..count], &mut self.buffer);

            // Only packets with a valid signature are a sign of life
            if !matches!(result, TunnResult::Err(_)) {
                self.unanswered = None;
            }

            loop {
                match result {
                    TunnResult::WriteToNetwork(packet) => {
                        let _ = self.udp.send_to(packet, self.endpoint);
                        // Packets that waited for the handshake
                        result = self.wireguard.decapsulate(None, &[], &mut self.buffer);
                    },
                    TunnResult::WriteToTunnelV4(packet, _) | TunnResult::WriteToTunnelV6(packet, _) => {
                        self.network.device.received.push_back(packet.to_vec());

                        break;
                    },
                    TunnResult::Done | TunnResult::Err(_) => break,
                }
            }
        }

        true
    }

    /// Runs WireGuard's timers and reports the state.
    fn tick(&mut self) {
        let mut expired = false;

        match self.wireguard.update_timers(&mut self.buffer) {
            TunnResult::WriteToNetwork(packet) => {
                let _ = self.udp.send_to(packet, self.endpoint);
            },
            TunnResult::Err(WireGuardError::ConnectionExpired) => expired = true,
            _ => {},
        }

        // After 90 seconds without an answer WireGuard gives up: Vapr tries again
        if expired {
            self.start_handshake();
        }

        let (handshake, sent, received, _, _) = self.wireguard.stats();
        let silent = self.unanswered.is_some_and(|since| since.elapsed() > ANSWER_TIME);
        let state = match handshake {
            _ if silent => STATE_NO_ANSWER,
            // An unused tunnel without keep-alive sleeps, that is no failure
            Some(age) if age < SESSION_TIME || self.connections.is_empty() => STATE_CONNECTED,
            None if self.started.elapsed() < HANDSHAKE_PATIENCE => STATE_CONNECTING,
            _ => STATE_NO_ANSWER,
        };
        self.shared.state.store(state, Ordering::Release);
        self.shared.sent.store(sent as u64, Ordering::Relaxed);
        self.shared.received.store(received as u64, Ordering::Relaxed);
        self.shared
            .handshake_age
            .store(handshake.map_or(-1, |age| age.as_secs() as i64), Ordering::Relaxed);

        let now = Instant::now();
        self.network.names.retain(|_, name| name.expires > now);
    }

    /// Lets the TCP/IP stack work and encrypts what it wants to send.
    fn run_stack(&mut self) {
        loop {
            let network = &mut self.network;
            network.interface.poll(NetInstant::now(), &mut network.device, &mut network.sockets);

            if network.device.outgoing.is_empty() {
                break;
            }

            while let Some(packet) = network.device.outgoing.pop_front() {
                if let TunnResult::WriteToNetwork(data) = self.wireguard.encapsulate(&packet, &mut self.buffer) {
                    // A full send buffer loses the packet, TCP sends it again
                    let _ = self.udp.send_to(data, self.endpoint);
                    self.unanswered.get_or_insert_with(Instant::now);
                }
            }
        }
    }

    /// Serves every connection and lets go of the finished ones.
    fn serve_connections(&mut self) {
        let mut finished = Vec::new();

        for (token, connection) in &mut self.connections {
            match connection.serve(&self.login, &self.config, &mut self.network) {
                Fate::Keep => {},
                fate => finished.push((*token, fate)),
            }
        }

        for (token, fate) in finished {
            let Some(mut connection) = self.connections.remove(&token) else {
                continue;
            };
            let _ = self.poll.registry().deregister(&mut connection.stream);

            if let Phase::Resolving { query, .. } = connection.phase {
                self.network.sockets.get_mut::<dns::Socket>(self.network.dns).cancel_query(query);
            }

            if let Some(link) = connection.link {
                let socket = self.network.sockets.get_mut::<tcp::Socket>(link.handle);

                if fate == Fate::Abort {
                    socket.abort();
                } else {
                    socket.close();
                }

                self.closing.push((link, Instant::now() + LINGER));
            }
        }
    }

    /// Removes the sockets that said goodbye.
    fn remove_closed(&mut self) {
        let network = &mut self.network;

        self.closing.retain(|(link, deadline)| {
            let state = network.sockets.get::<tcp::Socket>(link.handle).state();
            let done = matches!(state, tcp::State::Closed | tcp::State::TimeWait) || Instant::now() > *deadline;

            if done {
                network.remove(*link);
            }

            !done
        });
    }
}
