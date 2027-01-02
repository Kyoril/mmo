# Performance display

A small line in the lower right corner of the game: a dot coloured by the latency and, as the player likes,
frame rate, latency (realm / world node) and traffic as text. The tooltip always shows all values. Options,
Interface, "Performance": one main switch (off by default) and one switch for each text.

## Measuring

`PlayerConnector::SetMeasuring` switches it on. While it is off, no pings are sent.

- **Latency:** every 2 s the client sends `Ping` to the realm and to a directly connected world node; whoever the
  connection ends at answers with `Pong` and the same number. A node without a direct connection gets `PingNode`,
  which the realm passes on; the tooltip then says "via realm". The value is the average of the last five answers
  (`LatencyMeter`). An answer that is overdue by a second counts with the time waited so far, so a hanging server is
  seen. Packets are handled once per frame, so a value is exact to about one frame.
- **Traffic:** bytes of both connections, averaged over five seconds (`TrafficMeter`), without TCP/IP overhead.
- **Frame rate:** counted in `PerformanceDisplay.lua` over half a second.

Lua: `SetNetworkMeasuring(enabled)`, `GetNetworkStatistics()` (realm ms, node ms, route, bytes received and sent per
second; -1 ms = not measured yet; route 0 = no node, 1 = direct, 2 = through the realm).

Settings: `PerformanceDisplay`, `PerformanceShowFps`, `PerformanceShowLatency`, `PerformanceShowTraffic`.

## Design decisions

- Pings of their own instead of the time of other packets: these exist only now and then, and the keep-alive is rare.
- Off by default, so that it costs players who do not want it nothing.

Tests: `game_protocol_tests "[latency]"`, `world_server_tests "[latency]"`, `client_ui_tests "[performance_display]"`,
E2E `node_change_of_route` (both routes), pictures with the ui_test scenarios `performance_display` and
`options_performance`.
