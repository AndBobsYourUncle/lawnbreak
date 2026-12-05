"""Read-only probe of a Rain Bird LNK module.

Usage: RAINBIRD_PASSWORD=... python tools/probe_lnk.py <module-ip>   (needs: pip install pyrainbird)
Only getter calls; stops after the first failure to avoid the wrong-password lockout.
"""
import asyncio, os, sys, time
import aiohttp
from pyrainbird.async_client import AsyncRainbirdClient, AsyncRainbirdController

HOST = sys.argv[1]
CALLS = [
    "get_model_and_version", "get_controller_firmware_version", "get_serial_number",
    "get_wifi_params", "get_network_status", "get_server_mode",
    "get_available_stations", "get_current_date", "get_current_time",
    "get_rain_delay", "get_rain_sensor_state", "get_zone_states",
    "get_current_irrigation", "get_combined_controller_state", "get_schedule",
]

async def main():
    async with aiohttp.ClientSession() as s:
        ctl = AsyncRainbirdController(AsyncRainbirdClient(s, HOST, os.environ["RAINBIRD_PASSWORD"]))
        for i, name in enumerate(CALLS):
            t0 = time.monotonic()
            try:
                r = await getattr(ctl, name)()
                print(f"[{(time.monotonic()-t0)*1000:5.0f} ms] {name}: {r!r}")
            except Exception as e:
                print(f"[{(time.monotonic()-t0)*1000:5.0f} ms] {name}: ERROR {type(e).__name__}: {e}")
                if i == 0:
                    print("first call failed; stopping to avoid lockout"); return
            await asyncio.sleep(1)

asyncio.run(main())
