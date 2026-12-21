# MQTT equipment simulator

Run one virtual device per process. The publisher needs no Qt installation,
desktop application or database. It speaks MQTT 3.1.1 over anonymous TCP.
Use a trusted local network. The Docker broker listens on host loopback only.

## Quick start with Docker

Run these commands from the **repository root** with Docker Compose 2.20+
and its `include` support. The tools stack reuses the Mosquitto service in
the root Compose file. If another broker already owns port 1883, use the
Python option below instead of starting a second stack.

```sh
docker compose -f tools/docker-compose.yml up --build
```

This starts Mosquitto and a normal 1 Hz publisher. Stop it with Ctrl+C.
For individual scenarios, start only the broker and run the publisher as
a one-off container:

```sh
docker compose -f tools/docker-compose.yml up -d --wait mosquitto
docker compose -f tools/docker-compose.yml build simulator
docker compose -f tools/docker-compose.yml run --rm simulator --scenario overheat --count 60
docker compose -f tools/docker-compose.yml down
```

## Run directly with Python

Use Python 3.10+ and an existing broker. With only Python installed locally,
you can start the repository's broker separately on a Docker host using
`docker compose up -d --wait mosquitto` from the repository root.

Windows PowerShell:

```powershell
cd tools/mqtt-simulator
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe simulator.py --scenario normal
```

Linux or macOS:

```sh
cd tools/mqtt-simulator
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -r requirements.txt
python simulator.py --scenario normal
```

## Connect the dashboard

1. Use an Equipment Monitor build with `EQUIPMENT_WITH_MQTT=ON`.
2. In **Manage devices → Add device**, select **MQTT**, enter a name and use
   UUID `25bbd3a6-17a0-4c65-9709-635ea0541df8`. Leave the broker at
   `127.0.0.1:1883` for the local Compose stack. Leave credentials blank.
3. Choose **Test connection**, then **Save device**. The first valid live
   frame sets the device Online. A successful subscription alone is insufficient.

New registrations have no enabled alarm rule by default. To exercise the
seeded 80 °C rule, edit **Compressor A-17**, switch its transport to MQTT,
and run the publisher with `--device-id 9ad485f6-d455-4e19-92df-828aacdac061`.
This writes simulated readings into that device's history. Use the separate
demo UUID if you want to keep those histories apart.

## Scenarios

Run from the simulator folder using your virtual environment's Python.
The same arguments work after `docker compose -f tools/docker-compose.yml run --rm simulator`
from the repository root.

```sh
python simulator.py --scenario normal
python simulator.py --scenario overheat --count 60
python simulator.py --scenario spikes --seed 42 --count 60
python simulator.py --scenario disconnect --disconnect-after 5 --offline-seconds 12
python simulator.py --scenario disconnect --silent --offline-seconds 12
python simulator.py --scenario invalid --count 9
python simulator.py --scenario high-rate --rate 100 --count 1000
```

- **normal** oscillates around 70 °C with small random noise.
- **overheat** rises 0.5 °C per frame from 70 to 98 °C. At 1 Hz it first
  exceeds 80 °C after 21 seconds.
- **spikes** replaces 15% of readings on average with 88–110 °C excursions.
  A fixed seed repeats metric values, while timestamps and sequence numbers stay live.
- **disconnect** publishes offline, closes the client, waits, then reconnects
  and resumes with the same UUID. The broker stays running. Add `--silent` to
  leave the connection open and pause only telemetry. Use a pause longer than
  the dashboard timeout (10 seconds by default) to observe Stale → Online.
- **invalid** cycles through a valid frame, broken JSON, a mismatched UUID,
  a bad timestamp, a string temperature, excessive humidity, a duplicate and
  an older sequence. Nine messages should yield two accepted temperatures and
  six stored metric samples when the monitor is subscribed before the run.
- **high-rate** defaults to 100 frames/s using QoS 0. Each frame carries three
  metrics. Start with a bounded count. Actual throughput depends on the host
  and broker. QoS 0 does not guarantee delivery.

## Wire format and controls

The topic prefix is `equipment/v1/devices/<uuid>/`. The simulator sends live
JSON to `telemetry` with `device_id`, UTC `timestamp`, integer `sequence` and
`metrics` containing Celsius temperature, relative humidity (%) and voltage (V).
Telemetry uses QoS 1 except in high-rate mode and is never retained.
The retained `status` topic carries the device ID and `online` or `offline`.
Both a clean exit and the MQTT Last Will report offline.

Only run one publisher per UUID. Sequence values use Unix microseconds and
increase monotonically within the process. Keep clocks synchronized when
moving a device between machines. Use a different `--device-id` for each
additional process. The environment defaults are `DEVICE_ID`,
`EQUIPMENT_MQTT_HOST` and `EQUIPMENT_MQTT_PORT`. CLI arguments override them.

`--count` counts attempted telemetry frames, including invalid ones. The default
is continuous operation until Ctrl+C. `--rate` accepts 0.01–1000 Hz.
Use `--dry-run` to print tab-separated topic and payload pairs without a broker,
Paho or delays. It defaults to 12 frames. For example:

```sh
python simulator.py --scenario invalid --dry-run --count 9
python simulator.py --help
```

## Integration test

Start Mosquitto and build the MQTT-enabled Qt tests. In a Linux shell with
the Python environment activated, run from the repository root:

```sh
EQUIPMENT_TEST_PYTHON="$(command -v python)" ./build/linux-gcc/test_transport_factory externalSimulator
```

The test chooses a temporary UUID, launches all six scenarios plus silent
mode, and checks accepted samples, temperature excursions and status changes.
It shortens the receiver's freshness timeout to 500 ms for the test process.
