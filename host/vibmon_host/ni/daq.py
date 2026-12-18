"""NI-DAQmx hardware: the reference accelerometer and the shaker drive.

Reference: an IEPE accelerometer on an NI-9234 (CompactDAQ), sampled at 25.6 kS/s.
Drive:     a sine on an analog output (e.g. NI USB-6001 ao0) into an audio amplifier and shaker.

nidaqmx is imported lazily so the rest of the package works on machines without NI drivers.
NI-DAQmx runs on Windows (use the Parallels VM on macOS).
"""
from __future__ import annotations

import numpy as np


class ReferenceAccel:
    def __init__(self, channel: str = "cDAQ1Mod1/ai0", sensitivity_mv_per_g: float = 100.0,
                 rate: float = 25600.0, range_g: float = 5.0):
        import nidaqmx
        from nidaqmx.constants import AccelUnits, AccelSensitivityUnits, ExcitationSource, Coupling
        self.rate = rate
        self.task = nidaqmx.Task("vibmon_reference")
        ch = self.task.ai_channels.add_ai_accel_chan(
            channel, min_val=-range_g, max_val=range_g, units=AccelUnits.G,
            sensitivity=sensitivity_mv_per_g, sensitivity_units=AccelSensitivityUnits.MILLIVOLTS_PER_G,
            current_excit_source=ExcitationSource.INTERNAL, current_excit_val=0.002)
        ch.ai_coupling = Coupling.AC

    def capture(self, seconds: float) -> np.ndarray:
        from nidaqmx.constants import AcquisitionType
        n = int(seconds * self.rate)
        self.task.timing.cfg_samp_clk_timing(self.rate, sample_mode=AcquisitionType.FINITE, samps_per_chan=n)
        data = self.task.read(number_of_samples_per_channel=n, timeout=seconds + 5.0)
        self.task.stop()
        return np.asarray(data, dtype=float)

    def close(self) -> None:
        self.task.close()


class ShakerDrive:
    """Continuous sine on an analog output. volts_per_g is found once with the reference
    accelerometer (run the sweep with --calibrate) and stored in the profile."""

    def __init__(self, channel: str = "Dev1/ao0", rate: float = 5000.0, max_v: float = 5.0):
        import nidaqmx
        self.rate, self.max_v = rate, max_v
        self.task = nidaqmx.Task("vibmon_shaker")
        self.task.ao_channels.add_ao_voltage_chan(channel, min_val=-max_v, max_val=max_v)

    def play(self, hz: float, volts: float) -> None:
        from nidaqmx.constants import AcquisitionType, RegenerationMode
        volts = min(abs(volts), self.max_v)
        cycles = max(1, round(hz * 0.2))                 # whole cycles in ~0.2 s, so it loops seamlessly
        n = int(round(cycles * self.rate / hz))
        wave = volts * np.sin(2 * np.pi * cycles * np.arange(n) / n)
        self.task.stop()
        self.task.out_stream.regen_mode = RegenerationMode.ALLOW_REGENERATION
        self.task.timing.cfg_samp_clk_timing(self.rate, sample_mode=AcquisitionType.CONTINUOUS, samps_per_chan=n)
        self.task.write(wave, auto_start=False)
        self.task.start()

    def stop(self) -> None:
        self.task.stop()
        self.task.write([0.0], auto_start=True)

    def close(self) -> None:
        self.stop()
        self.task.close()
