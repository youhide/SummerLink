# Service discovery and selection

The directory is optional. A regional service can be configured with its own catalog identity and a private heartbeat key, or run standalone. The service sends registration and renewal packets from its actual listening UDP socket. The catalog records the source address of the proved registration; the advertised service endpoint is not supplied by client configuration or by a separate heartbeat process.

```text
 catalog: SLD1 registration and leases
                 |
      observed source address
                 |
 regional service (one UDP socket)
     SLD1 -> catalog replies
     SLP1 -> same-size ping response
     SLR1 -> room and relay
                 ^
            discovery client
```

The registration state machine uses a five-second attempt deadline, 250 ms retry spacing and ten-second renewal interval. It only accepts authenticated replies from the configured catalog address, matching the currently active client nonce or challenge. It never blocks the regional receive loop while awaiting the catalog. The service can continue handling rooms when the optional catalog is unavailable.

A live lease for one observed UDP endpoint excludes other identities claiming that same endpoint. Catalog restarts drop all leases; stopped services disappear after 30 seconds. A lease indicates recent authenticated registration, not room availability or game readiness.

## Client selection

- `list CATALOG:PORT` parses at most 16 valid entries with unique node IDs and endpoints, bounded labels and positive lease lifetimes. It rejects malformed replies in full. The catalog is not a trust root for games or operators.
- `select CATALOG:PORT` retrieves the directory snapshot and sends one short challenge per candidate from a local UDP client socket. Each attempt has a 250 ms deadline; the complete sequential probe phase is bounded by 16 attempts. Expired entries and endpoints without matching responses are omitted.
- `probe REGION:PORT` measures a directly configured service and needs no catalog.

Selection emits `SLD1 measured` followed by `ID REGION ENDPOINT RTT_US`, sorted by measured round-trip duration; ties sort by node ID. The measurements are single local samples, not geographical latency, gameplay latency, available room counts, or a match-quality guarantee. They are not persisted.

All addresses are IPv4 loopback only. A ping is exactly 20 bytes: four ASCII bytes `SLP1` and a fresh 16-byte random nonce. A response is exactly 20 bytes: `SLQ1` and the same nonce, sent only to the observed source. Invalid sizes, all-zero nonces, other markers and non-loopback sources are refused. The client accepts only the matching nonce from its connected endpoint. This provides a bounded, non-amplifying reachability probe, not service identity authentication; room admission still requires its independently provisioned role key.

## Reproducible local tests

```sh
cargo test --locked --test discovery
cargo test --locked --test loopback
```

The first suite exercises challenge and acknowledgement loss, wrong-source and stale responses, retries, renewal scheduling, expiration, unique endpoint enforcement, strict list parsing and exact-size nonce-echo matching. The second starts a real catalog process, two independent regional service processes and the client executable. It checks that both discovered addresses are the actual room service endpoints, admits a room HELLO at a listed endpoint, measures and sorts reachability, stops one regional service while its catalog lease is still present, and confirms that it is no longer selected. Direct probing still works after the catalog stops.

The ESP32 firmware does not use this selection path yet. Remote identities, encryption, authenticated public directory replies, abuse controls, repeated quality measurements and automatic direct-versus-relay connectivity selection remain to be designed. No Internet endpoints or external services are accessed.

## Stadium private-room selection

The current catalog lists only authenticated loopback regional service
endpoints and measured local reachability; it does not advertise private
Stadium rooms or provide their keys. Do not use a plain `select` result as
proof that a service hosts the exact encrypted game profile. The reviewed
owner chooses the private regional endpoint and prepares a fresh
[Stadium room bundle](pair.md#prepare-a-private-stadium-room-in-one-command)
for that endpoint. The checker binds both role records and both UART streams
to this exact address and the same session. This reduces manual setup while
leaving the catalog optional and no public matchmaking service enabled.
