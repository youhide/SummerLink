//! Owner-private bounded filesystem mailbox. No network listener or public
//! credential channel; polling never waits on another process.
use std::{
    fs::{self, File, OpenOptions},
    io::{self, Read, Write},
    net::SocketAddr,
    os::unix::fs::{DirBuilderExt, MetadataExt, OpenOptionsExt, PermissionsExt},
    path::{Path, PathBuf},
    time::{Duration, Instant},
};
use summerlink_directory::{
    broker::{Broker, MAX_REQUEST, MAX_RESPONSE},
    hex,
    region::Region,
    unhex,
};
const SLOTS: usize = 8;
fn invalid() -> io::Error {
    io::Error::new(
        io::ErrorKind::InvalidInput,
        "invalid private broker request or file",
    )
}
fn random<const N: usize>() -> io::Result<[u8; N]> {
    let mut a = [0; N];
    File::open("/dev/urandom")?.read_exact(&mut a)?;
    Ok(a)
}
fn private_directory(path: &Path) -> io::Result<(PathBuf, u32)> {
    let path = path.canonicalize()?;
    let m = fs::metadata(&path)?;
    if !m.is_dir() || m.permissions().mode() & 0o077 != 0 {
        return Err(invalid());
    }
    Ok((path, m.uid()))
}
fn reserve(path: &Path) -> io::Result<File> {
    OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(path)
}
fn read_private(path: &Path, owner: u32, max: usize) -> io::Result<String> {
    let m = fs::symlink_metadata(path)?;
    if !m.is_file() || m.uid() != owner || m.permissions().mode() & 0o077 != 0 {
        return Err(invalid());
    }
    let f = File::open(path)?;
    let opened = f.metadata()?;
    if opened.dev() != m.dev() || opened.ino() != m.ino() {
        return Err(invalid());
    }
    let mut text = String::new();
    f.take((max + 1) as u64).read_to_string(&mut text)?;
    if text.len() > max {
        return Err(invalid());
    }
    Ok(text)
}
fn write_new(path: &Path, text: &str) -> io::Result<()> {
    let mut f = reserve(path)?;
    f.write_all(text.as_bytes())
}
fn publish(temp: &Path, target: &Path, text: &str) -> io::Result<()> {
    write_new(temp, text)?;
    let result = fs::hard_link(temp, target); // atomic publish, never overwrite
    let _ = fs::remove_file(temp);
    result
}
struct Marker(PathBuf);
impl Drop for Marker {
    fn drop(&mut self) {
        let _ = fs::remove_file(&self.0);
    }
}
fn slot_lock(dir: &Path, i: usize) -> PathBuf {
    dir.join(format!("slot-{i}.lock"))
}
fn packet_path(dir: &Path, i: usize, nonce: &str, kind: &str) -> PathBuf {
    dir.join(format!("slot-{i}-{nonce}.{kind}"))
}
pub struct LocalBroker {
    dir: PathBuf,
    _marker: Marker,
    broker: Broker,
    owner: u32,
}
impl LocalBroker {
    pub fn bind(path: &Path) -> io::Result<Self> {
        let (dir, owner) = private_directory(path)?;
        let active = dir.join("service.active");
        write_new(&active, "SLB1")?;
        Ok(Self {
            dir,
            _marker: Marker(active),
            broker: Broker::default(),
            owner,
        })
    }
    pub fn poll(&mut self, now: u64, region: &mut Region, endpoint: SocketAddr) {
        self.broker.prune(now, region);
        // Exactly eight known slot locks are examined per iteration: no
        // directory scan, no caller-supplied path and no blocking connection.
        for i in 0..SLOTS {
            let lock = slot_lock(&self.dir, i);
            let Ok(nonce) = read_private(&lock, self.owner, 32) else {
                continue;
            };
            if unhex::<16>(&nonce).is_none() {
                continue;
            }
            let req = packet_path(&self.dir, i, &nonce, "request");
            let Ok(request) = read_private(&req, self.owner, MAX_REQUEST) else {
                continue;
            };
            if fs::remove_file(&req).is_err() {
                continue;
            } // consume exactly once
            if read_private(&lock, self.owner, 32).ok().as_deref() != Some(&nonce) {
                continue;
            }
            let response = self
                .broker
                .handle(now, region, endpoint, request.as_bytes(), || random().ok())
                .unwrap_or_else(|| "SLB1 rejected".into());
            let resp = packet_path(&self.dir, i, &nonce, "response");
            let tmp = packet_path(&self.dir, i, &nonce, "response-tmp");
            let _ = publish(&tmp, &resp, &response);
            if read_private(&lock, self.owner, 32).ok().as_deref() != Some(&nonce) {
                let _ = fs::remove_file(resp);
            }
        }
    }
}
struct Slot {
    dir: PathBuf,
    index: usize,
    nonce: String,
    owner: u32,
}
impl Drop for Slot {
    fn drop(&mut self) {
        for kind in ["request", "request-tmp", "response", "response-tmp"] {
            let _ = fs::remove_file(packet_path(&self.dir, self.index, &self.nonce, kind));
        }
        let lock = slot_lock(&self.dir, self.index);
        if read_private(&lock, self.owner, 32).ok().as_deref() == Some(&self.nonce) {
            let _ = fs::remove_file(lock);
        }
    }
}
fn exchange(path: &Path, request: &str) -> io::Result<String> {
    let (dir, owner) = private_directory(path)?;
    if read_private(&dir.join("service.active"), owner, 4)? != "SLB1" {
        return Err(invalid());
    }
    let nonce = hex(&random::<16>()?);
    let mut slot = None;
    for i in 0..SLOTS {
        match reserve(&slot_lock(&dir, i)) {
            Ok(mut f) => {
                f.write_all(nonce.as_bytes())?;
                slot = Some(Slot {
                    dir: dir.clone(),
                    index: i,
                    nonce: nonce.clone(),
                    owner,
                });
                break;
            }
            Err(e) if e.kind() == io::ErrorKind::AlreadyExists => continue,
            Err(e) => return Err(e),
        }
    }
    let slot =
        slot.ok_or_else(|| io::Error::new(io::ErrorKind::WouldBlock, "local broker busy"))?;
    let req = packet_path(&dir, slot.index, &nonce, "request");
    let tmp = packet_path(&dir, slot.index, &nonce, "request-tmp");
    let resp = packet_path(&dir, slot.index, &nonce, "response");
    publish(&tmp, &req, request)?;
    let deadline = Instant::now() + Duration::from_secs(2);
    loop {
        match read_private(&resp, owner, MAX_RESPONSE) {
            Ok(value) => return Ok(value),
            Err(e) if e.kind() == io::ErrorKind::NotFound => {}
            Err(e) => return Err(e),
        }
        if Instant::now() >= deadline {
            return Err(io::Error::new(
                io::ErrorKind::TimedOut,
                "local broker timed out",
            ));
        }
        std::thread::sleep(Duration::from_millis(10));
    }
}
fn credential(fields: &[&str], role: u8) -> io::Result<String> {
    if unhex::<8>(fields[2]).is_none()
        || unhex::<8>(fields[3]).is_none()
        || !fields[4].parse::<SocketAddr>().is_ok_and(|a| {
            summerlink_directory::discovery::local_endpoint(a)
                || summerlink_directory::private_lan::private_endpoint(a)
        })
        || unhex::<32>(fields[5]).is_none()
    {
        return Err(invalid());
    }
    Ok(format!(
        "SLB1 credentials {} {} {} {role} {}\n",
        fields[2], fields[3], fields[4], fields[5]
    ))
}
pub fn create(path: &Path, role_file: &Path, invite_file: &Path) -> io::Result<()> {
    let role_file = new_output(role_file)?;
    let invite_file = new_output(invite_file)?;
    if role_file == invite_file {
        return Err(invalid());
    }
    let response = exchange(path, "SLB1 create")?;
    let f: Vec<_> = response.split(' ').collect();
    if f.len() != 8 || f[0] != "SLB1" || f[1] != "created" || unhex::<32>(f[6]).is_none() {
        return Err(invalid());
    }
    let role = credential(&f, 0)?;
    let invitation = format!("{} {}\n", f[2], f[6]);
    publish_private_pair([role_file, invite_file], [&role, &invitation])
}
pub fn join(path: &Path, invite_file: &Path, role_file: &Path) -> io::Result<()> {
    let meta = fs::symlink_metadata(invite_file)?;
    let input = read_private(invite_file, meta.uid(), 128)?;
    let f: Vec<_> = input.trim_end_matches('\n').split(' ').collect();
    if f.len() != 2 || unhex::<8>(f[0]).is_none() || unhex::<32>(f[1]).is_none() {
        return Err(invalid());
    }
    // Refuse existing output before consuming a one-time invitation.
    let role_file = new_output(role_file)?;
    let response = exchange(path, &format!("SLB1 join {} {}", f[0], f[1]))?;
    let r: Vec<_> = response.split(' ').collect();
    if r.len() != 7 || r[0] != "SLB1" || r[1] != "joined" || r[2] != f[0] {
        return Err(invalid());
    }
    let record = credential(&r, 1)?;
    let staged = stage_private_file(&role_file, &record)?;
    fs::hard_link(&staged.path, &role_file)
}
/// Stage complete, synced credentials in the destination filesystem before
/// publishing any final pathname. A killed writer can leave an owner-private
/// temporary file, but never an empty/truncated published UART file.
struct StagedPrivateFile {
    path: PathBuf,
}
impl Drop for StagedPrivateFile {
    fn drop(&mut self) {
        let _ = fs::remove_file(&self.path);
    }
}
fn stage_private_file(destination: &Path, contents: &str) -> io::Result<StagedPrivateFile> {
    let parent = destination.parent().ok_or_else(invalid)?;
    let path = parent.join(format!(".summerlink-pair-{}.tmp", hex(&random::<16>()?)));
    let mut file = reserve(&path)?;
    let staged = StagedPrivateFile { path };
    file.write_all(contents.as_bytes())?;
    file.sync_all()?;
    Ok(staged)
}
fn remove_if_same_file(destination: &Path, staged: &Path) {
    if let (Ok(a), Ok(b)) = (
        fs::symlink_metadata(destination),
        fs::symlink_metadata(staged),
    ) {
        if a.dev() == b.dev() && a.ino() == b.ino() {
            let _ = fs::remove_file(destination);
        }
    }
}
fn new_output(path: &Path) -> io::Result<PathBuf> {
    let parent = path
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    let (parent, _) = private_directory(parent)?;
    let dest = parent.join(path.file_name().ok_or_else(invalid)?);
    match fs::symlink_metadata(&dest) {
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok(dest),
        Ok(_) => Err(io::Error::new(
            io::ErrorKind::AlreadyExists,
            "private output already exists",
        )),
        Err(e) => Err(e),
    }
}
fn publish_private_pair(output_files: [PathBuf; 2], contents: [&str; 2]) -> io::Result<()> {
    if output_files[0] == output_files[1] {
        return Err(invalid());
    }
    let a = stage_private_file(&output_files[0], contents[0])?;
    let b = stage_private_file(&output_files[1], contents[1])?;
    fs::hard_link(&a.path, &output_files[0])?;
    if let Err(e) = fs::hard_link(&b.path, &output_files[1]) {
        remove_if_same_file(&output_files[0], &a.path);
        return Err(e);
    }
    Ok(())
}
/// Prepare two private UART files. Read and validate first, then reserve both
/// output paths. The actual local user must still authorize START on device.
pub fn provision_pair(
    role_files: [&Path; 2],
    wifi_files: [&Path; 2],
    output_files: [&Path; 2],
) -> io::Result<()> {
    use summerlink_directory::pair::{build_pair, RoleRecord, WifiFields};
    let read = |path: &Path, max: usize| {
        let meta = fs::symlink_metadata(path)?;
        read_private(path, meta.uid(), max)
    };
    let err = |e: summerlink_directory::pair::PairError| {
        io::Error::new(io::ErrorKind::InvalidInput, e.to_string())
    };
    let a = RoleRecord::parse(&read(role_files[0], 256)?).map_err(err)?;
    let b = RoleRecord::parse(&read(role_files[1], 256)?).map_err(err)?;
    let wifi = [
        WifiFields::parse(&read(wifi_files[0], 128)?).map_err(err)?,
        WifiFields::parse(&read(wifi_files[1], 128)?).map_err(err)?,
    ];
    let bundle = build_pair(a, b, wifi, || random().ok()).map_err(err)?;
    let output_files = [new_output(output_files[0])?, new_output(output_files[1])?];
    publish_private_pair(output_files, [&bundle[0], &bundle[1]])
}

pub fn provision_direct_pair(
    session: &str,
    inputs: [&Path; 2],
    output_files: [&Path; 2],
) -> io::Result<()> {
    use summerlink_directory::{
        pair::{build_direct_pair, DirectFields, PairError},
        unhex,
    };
    let err = |e: PairError| io::Error::new(io::ErrorKind::InvalidInput, e.to_string());
    let session = u64::from_be_bytes(unhex(session).ok_or_else(|| err(PairError::Session))?);
    let read = |path: &Path| {
        let meta = fs::symlink_metadata(path)?;
        read_private(path, meta.uid(), 144)
    };
    let peers = [
        DirectFields::parse(&read(inputs[0])?).map_err(err)?,
        DirectFields::parse(&read(inputs[1])?).map_err(err)?,
    ];
    let output_files = [new_output(output_files[0])?, new_output(output_files[1])?];
    let bundle = build_direct_pair(session, peers, || random().ok()).map_err(err)?;
    publish_private_pair(output_files, [&bundle[0], &bundle[1]])
}

/// Create a fresh owner-only hierarchy; publish complete private files and
/// the readiness receipt last. An interrupted preparation has no READY
/// marker and must not be consumed. No network or serial action is taken.
pub fn prepare_stadium_room(
    endpoint: SocketAddr,
    wifi_files: [&Path; 2],
    output: &Path,
) -> io::Result<()> {
    use summerlink_directory::pair::{build_stadium_room, WifiFields};
    let err = |e: summerlink_directory::pair::PairError| {
        io::Error::new(io::ErrorKind::InvalidInput, e.to_string())
    };
    let dest = new_output(output)?;
    let (_, owner) = private_directory(dest.parent().ok_or_else(invalid)?)?;
    let wifi = [
        WifiFields::parse(&read_private(wifi_files[0], owner, 128)?).map_err(err)?,
        WifiFields::parse(&read_private(wifi_files[1], owner, 128)?).map_err(err)?,
    ];
    let bundle = build_stadium_room(endpoint, wifi, || random().ok()).map_err(err)?;
    write_stadium_bundle(&dest, &bundle)
}
fn write_stadium_bundle(
    dest: &Path,
    bundle: &summerlink_directory::pair::StadiumRoomBundle,
) -> io::Result<()> {
    let files = [
        (dest.join("region/rooms.local"), bundle.region.as_str()),
        (dest.join("player-0/role.local"), bundle.roles[0].as_str()),
        (dest.join("player-1/role.local"), bundle.roles[1].as_str()),
        (dest.join("player-0/uart.local"), bundle.uart[0].as_str()),
        (dest.join("player-1/uart.local"), bundle.uart[1].as_str()),
    ];
    publish_private_bundle(
        dest,
        &["region", "player-0", "player-1"],
        files,
        &bundle.ready,
    )
}
fn publish_private_bundle<'a>(
    dest: &Path,
    dirs: &[&str],
    files: impl IntoIterator<Item = (PathBuf, &'a str)>,
    receipt: &str,
) -> io::Result<()> {
    let make = |path: &Path| fs::DirBuilder::new().mode(0o700).create(path);
    make(dest)?;
    for name in dirs {
        make(&dest.join(name))?;
    }
    for (path, contents) in files {
        let staged = stage_private_file(&path, contents)?;
        fs::hard_link(&staged.path, &path)?;
    }
    for name in dirs {
        File::open(dest.join(name))?.sync_all()?;
    }
    let ready = dest.join("READY");
    let staged = stage_private_file(&ready, receipt)?;
    fs::hard_link(&staged.path, &ready)?;
    let synced = File::open(dest)
        .and_then(|f| f.sync_all())
        .and_then(|_| File::open(dest.parent().ok_or_else(invalid)?))
        .and_then(|f| f.sync_all());
    if let Err(e) = synced {
        remove_if_same_file(&ready, &staged.path);
        return Err(e);
    }
    Ok(())
}
/// Generate catalog and separate node/reader credentials from explicitly
/// owner-authored metadata. No registration or network action is performed.
pub fn prepare_owner_catalog(metadata: &Path, output: &Path) -> io::Result<()> {
    use summerlink_directory::{
        discovery::{valid_profile, Scope},
        token, Directory, MAX_NODES,
    };
    let dest = new_output(output)?;
    let (_, owner) = private_directory(dest.parent().ok_or_else(invalid)?)?;
    let input = read_private(metadata, owner, 1024_usize)?;
    let reader = random::<32>()?;
    let mut check = Directory::owner(Scope::Loopback, reader).ok_or_else(invalid)?;
    let mut config = format!("reader {}\n", hex(&reader));
    let mut receipt = "SUMMERLINK-OWNER-CATALOG-1\n".to_string();
    let mut files = vec![(dest.join("reader.key"), format!("{}\n", hex(&reader)))];
    let mut count = 0;
    for line in input.lines() {
        let f: Vec<_> = line.split(' ').collect();
        if f.len() != 3
            || !token(f[0], 16)
            || !token(f[1], 16)
            || !valid_profile(f[2])
            || count >= MAX_NODES
        {
            return Err(invalid());
        }
        let key = random::<32>()?;
        if !check.provision_owner(f[0], f[1], f[2], key) {
            return Err(invalid());
        }
        config.push_str(&format!("node {} {} {} {}\n", f[0], f[1], f[2], hex(&key)));
        receipt.push_str(&format!("node {} {} {}\n", f[0], f[1], f[2]));
        files.push((
            dest.join("nodes").join(format!("{}.key", f[0])),
            format!("{}\n", hex(&key)),
        ));
        count += 1;
    }
    if count == 0 {
        return Err(invalid());
    }
    files.push((dest.join("catalog.local"), config));
    publish_private_bundle(
        &dest,
        &["nodes"],
        files.iter().map(|(p, s)| (p.clone(), s.as_str())),
        &receipt,
    )
}

fn read_stadium_room(path: &Path) -> io::Result<summerlink_directory::pair::StadiumRoomBundle> {
    use summerlink_directory::pair::{verify_stadium_room, StadiumRoomBundle};
    if !fs::symlink_metadata(path)?.is_dir() {
        return Err(invalid());
    }
    let (dir, owner) = private_directory(path)?;
    // Reject symlinked or non-private child directories as well as files.
    for name in ["region", "player-0", "player-1"] {
        let m = fs::symlink_metadata(dir.join(name))?;
        if !m.is_dir() || m.uid() != owner || m.permissions().mode() & 0o077 != 0 {
            return Err(invalid());
        }
    }
    let read = |name: &str, max| read_private(&dir.join(name), owner, max);
    let bundle = StadiumRoomBundle {
        ready: read("READY", 256)?,
        region: read("region/rooms.local", 256)?,
        roles: [
            read("player-0/role.local", 256)?,
            read("player-1/role.local", 256)?,
        ],
        uart: [
            read("player-0/uart.local", 512)?,
            read("player-1/uart.local", 512)?,
        ],
    };
    verify_stadium_room(&bundle)
        .map_err(|e| io::Error::new(io::ErrorKind::InvalidInput, e.to_string()))?;
    Ok(bundle)
}
pub fn check_stadium_room(path: &Path) -> io::Result<()> {
    read_stadium_room(path)?;
    println!("Private Stadium room bundle verified; no network or device action performed.");
    Ok(())
}
pub fn prepare_stadium_rematch(previous: &Path, output: &Path) -> io::Result<()> {
    let retired = read_stadium_room(previous)?;
    let dest = new_output(output)?;
    let (_, owner) = private_directory(dest.parent().ok_or_else(invalid)?)?;
    let (retired_dir, previous_owner) = private_directory(previous)?;
    if owner != previous_owner || dest.starts_with(retired_dir) {
        return Err(invalid());
    }
    let bundle = summerlink_directory::pair::build_stadium_rematch(&retired, || random().ok())
        .map_err(|e| io::Error::new(io::ErrorKind::InvalidInput, e.to_string()))?;
    write_stadium_bundle(&dest, &bundle)?;
    println!("Fresh Stadium room prepared; old room not revoked by this command. Use only new credentials after a cold reset and manual START.");
    Ok(())
}
