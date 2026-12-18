"""Drive NI FlexLogger from Python with the FlexLogger Automation API (niflexlogger-automation).

FlexLogger owns the logging: it records the reference accelerometer and its own channels to TDMS.
This script starts and stops the test, names the log file, stamps test properties (DUT, firmware,
profile), writes the device's measurements into FlexLogger user-defined variable channels so they
land in the same TDMS file on the same timeline, and adds a note at every sweep step.

Create these user-defined variable channels in the FlexLogger project (writable):
    DUT_peak_hz, DUT_peak_mg, DUT_rms_mg, DUT_alarm, Sweep_cmd_hz, Step_pass
"""
from __future__ import annotations

import datetime as _dt
from pathlib import Path
from typing import Optional

DUT_CHANNELS = ("DUT_peak_hz", "DUT_peak_mg", "DUT_rms_mg", "DUT_alarm", "Sweep_cmd_hz", "Step_pass")


class FlexLoggerSession:
    def __init__(self, project_path: str | Path, log_dir: Optional[str | Path] = None,
                 attach: bool = False, server_port: Optional[int] = None):
        self.project_path = str(project_path)
        self.log_dir = str(log_dir) if log_dir else None
        self.attach = attach
        self.server_port = server_port
        self.app = self.project = self.session = self.channels = None
        self.missing: set[str] = set()

    def __enter__(self) -> "FlexLoggerSession":
        from flexlogger.automation import Application
        if self.attach:                       # FlexLogger already open with automation enabled
            self.app = Application(server_port=self.server_port)
            self.project = self.app.get_active_project() or self.app.open_project(self.project_path)
        else:
            self.app = Application.launch()
            self.project = self.app.open_project(self.project_path)
        self.channels = self.project.open_channel_specification_document()
        names = set(self.channels.get_channel_names())
        self.missing = {c for c in DUT_CHANNELS if c not in names}
        self.session = self.project.test_session
        return self

    def configure(self, profile_name: str, dut_id: str, firmware: str) -> None:
        log = self.project.open_logging_specification_document()
        stamp = _dt.datetime.now().strftime("%Y%m%d_%H%M%S")
        if self.log_dir:
            log.set_log_file_base_path(self.log_dir)
        log.set_log_file_name(f"vibmon_{profile_name}_{stamp}")
        log.set_log_file_description(f"Vibration qualification of {dut_id} against NI reference")
        from flexlogger.automation import TestProperty
        log.set_test_properties([
            TestProperty("DUT", dut_id, False),
            TestProperty("Firmware", firmware, False),
            TestProperty("Profile", profile_name, False),
        ])

    def start(self) -> None:
        self.session.start()

    def note(self, text: str) -> None:
        self.session.add_note(text)

    def write(self, name: str, value: float) -> None:
        if name not in self.missing:
            self.channels.set_channel_value(name, float(value))

    def read(self, name: str) -> float:
        return self.channels.get_channel_value(name).value

    def log_files(self):
        from flexlogger.automation import LogFileType
        return self.project.open_logging_specification_document().get_log_files(LogFileType.TDMS)

    def __exit__(self, *exc) -> None:
        try:
            if self.session is not None:
                self.session.stop()
        finally:
            if self.app is not None:
                if self.attach:
                    self.app.disconnect()
                else:
                    self.project.close()
                    self.app.close()
