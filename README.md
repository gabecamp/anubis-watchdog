# Anubis Watchdog

Remote recovery watchdog for unresponsive Linux servers using ESP32-C3 and Tailscale.

## Features

- **Heartbeat monitoring**: HTTP health checks on configurable endpoint
- **Multi-stage recovery**: Graceful reboot → forced power-off → power-on sequence
- **Safe relay driver**: Bounded pulses, inactive default, hard maximum activation time
- **Telegram alerts**: Instant notifications on failure and recovery
- **Web config UI**: Easy setup without reflashing
- **Tailscale integration**: Direct access via your tailnet (TailTiny support planned)

## Hardware

- **ESP32-C3** (single-core, low power, ~$3)
- **5V relay module** (opto-isolated, dry contacts)
- **Independent power supply** (USB or battery)

## Quick Start

1. **Clone & build:**
   ```bash
   git clone https://github.com/<username>/anubis-watchdog
   cd anubis-watchdog-c3
   arduino-cli compile --fqbn esp32:esp32:esp32c3
   ```

2. **Flash:**
   ```bash
   arduino-cli upload --fqbn esp32:esp32:esp32c3 --port /dev/ttyUSB0
   ```

3. **Configure:** Open `http://<esp-ip>/` and set:
   - Heartbeat URL (e.g., `http://anubis.local:8080/health`)
   - Relay GPIO pin (default: 3)
   - Recovery thresholds and timeouts
   - Enable auto-recovery

4. **Wire relay:** Connect relay COM/NO dry contacts across motherboard PWR_SW pins (not GPIO).

## Configuration

| Setting | Default | Notes |
|---------|---------|-------|
| Heartbeat URL | `http://anubis.taile76228.ts.net` | Full URL with port if needed |
| Relay Pin | GPIO3 | Adjust for your board |
| Pulse Duration | 100ms | Brief power button press |
| Long Press | 3000ms | Force-off duration |
| Fail Threshold | 3 | Consecutive failures before unhealthy |
| Cooldown | 300s | Wait between recovery attempts |
| Retry Limit | 3 | Max automatic recoveries per incident |
| Auto-Recovery | Off | Enable only after testing |

## Recovery Flow

1. **Healthy**: Heartbeat checks every 10s
2. **Suspect** (1-2 failures): Retry at 5s intervals
3. **Unhealthy** (threshold reached): Alert, start recovery
4. **Force Off**: 3s power button hold (emulated via relay)
5. **Power On**: Brief pulse to wake (100ms)
6. **Verify**: Wait 30s for heartbeat recovery
7. **Cooldown**: 5m pause before next check
8. **Lockout**: After retry limit, disable automation

## Safety Features

- Relay inactive on boot (safe default)
- Hard 10s maximum activation limit in firmware
- Cooldown enforced between attempts
- Retry limit prevents infinite loops
- Manual disable via config UI
- Bounded pulse timing (no indefinite holds)

## Tailscale Integration (Future)

TailTiny support is planned for direct Tailscale connectivity. For now, use:
- Subnet routing: Configure your Tailscale gateway to expose local network
- mDNS: Access at `anubis-watchdog.local` on local WiFi

## Development

- **Arduino IDE**: Fully compatible with Arduino 2.x
- **Platform.io**: Via `platformio.ini`
- **Logs**: Serial monitor at 115200 baud

## Troubleshooting

| Issue | Solution |
|-------|----------|
| Can't connect to WiFi | Check SSID/password, verify 2.4GHz network |
| Heartbeat always fails | Verify URL is accessible from same network |
| Relay doesn't click | Check GPIO pin, verify relay module powered |
| Config page not loading | Restart board, check IP address |

## License

MIT

## Author

Built for Anubis remote recovery system.
