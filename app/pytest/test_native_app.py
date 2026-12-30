"""
Native simulator tests — boot verification, app testing, and BLE integration.

Tests are organized into two classes:

  TestNativeSim     — Core tests (boot, app launch/close, screenshot). No BLE.
  TestNativeSimBLE  — BLE boot verification. Requires BLEAK_ADAPTER env var.

Usage examples::

    # Boot verification (no BLE)
    pytest test_native_app.py::TestNativeSim::test_boots -s

    # Launch a specific app
    pytest test_native_app.py::TestNativeSim::test_app_launches -s --app Calc

    # Take a screenshot
    pytest test_native_app.py::TestNativeSim::test_app_screenshot -s --app Calc

    # All non-BLE tests
    pytest test_native_app.py::TestNativeSim -s --app Calc

    # BLE boot verification (requires BLEAK_ADAPTER env var)
    BLEAK_ADAPTER=hci0 pytest test_native_app.py::TestNativeSimBLE -s

Options:
    --app NAME          Application name to launch (e.g. "Calculator")
    --exe-path PATH     Path to zephyr.exe (auto-detected if not provided)
    --screenshot-dir DIR  Directory for screenshots (default: /tmp)
"""

import ctypes
import math
import os
import re
import subprocess
import time
from pathlib import Path

import pytest
from native_sim_runner import NativeSimDevice

BOOT_TIMEOUT = 15  # seconds
# Boot marker: fired by zsw_ui_controller after the watchface is up.
BOOT_MARKER = "UI Controller initialized"

# ── Override conftest autouse fixtures ────────────────────────
# The global conftest.py has autouse fixtures (prepare_device, reset_device,
# uart_logs) that depend on device_config, which triggers device parametrization.
# Native_sim tests manage their own process — override these to be no-ops.

@pytest.fixture(autouse=True)
def prepare_device():
    yield


@pytest.fixture(autouse=True)
def reset_device():
    yield


@pytest.fixture(scope="function", autouse=True)
def uart_logs():
    yield None


# ── Helpers ───────────────────────────────────────────────────

def _find_exe(request):
    """Find the native_sim executable (build output or CI artifact)."""
    custom = request.config.getoption("--exe-path")
    if custom:
        return os.path.abspath(custom)

    repo_root = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", ".."))

    # Default build output
    build_exe = os.path.join(repo_root, "app", "build", "app", "zephyr", "zephyr.exe")
    if os.path.isfile(build_exe):
        return build_exe

    # CI artifact (downloaded into app/pytest/ by GitHub Actions)
    ci_exe = os.path.join(os.path.dirname(__file__), "zswatch_native_sim_64.exe")
    if os.path.isfile(ci_exe):
        return os.path.abspath(ci_exe)

    return None


# ── Non-BLE tests ────────────────────────────────────────────

@pytest.mark.linux_only
class TestNativeSim:
    """Core native_sim tests — no BLE required."""

    @pytest.fixture(scope="class")
    def sim(self, request):
        exe = _find_exe(request)
        if not exe:
            pytest.skip("No native_sim executable found (build or provide --exe-path)")

        device = NativeSimDevice(exe_path=exe)
        device.start()

        booted = device.wait_for_log(BOOT_MARKER, timeout=BOOT_TIMEOUT)
        if not booted:
            logs = device.get_logs()
            device.stop()
            pytest.fail(
                f"native_sim failed to boot within {BOOT_TIMEOUT}s.\n"
                f"Last 30 log lines:\n" + "\n".join(logs.splitlines()[-30:])
            )

        yield device
        device.stop()

    def test_boots(self, sim):
        """Verify native_sim boots successfully."""
        assert BOOT_MARKER in sim.get_logs()
        crash = sim.has_crash()
        if crash:
            logs = sim.get_logs()
            last_lines = "\n".join(logs.splitlines()[-30:])
            assert False, (
                f"Crash detected during boot: {crash}\n"
                f"Last 30 log lines:\n{last_lines}"
            )

    def test_app_launches(self, sim, request):
        """Launch an application and verify it does not crash."""
        app_name = request.config.getoption("--app") or "Calc"

        sim.shell_command(f"app launch {app_name}")
        time.sleep(2)

        crash = sim.has_crash()
        if crash:
            last_lines = "\n".join(sim.get_logs().splitlines()[-30:])
            assert False, (
                f"Crash detected after launching {app_name}: {crash}\n"
                f"Last 30 log lines:\n{last_lines}"
            )

        sim.shell_command("app state")
        time.sleep(0.5)
        print(f"\n=== Shell output ===\n{sim.get_shell_output()}")

    def test_app_screenshot(self, sim, request):
        """Launch an app, take a screenshot, and print the path."""
        app_name = request.config.getoption("--app") or "Calc"
        screenshot_dir = request.config.getoption("--screenshot-dir") or "/tmp"

        sim.shell_command(f"app launch {app_name}")
        time.sleep(2)
        crash = sim.has_crash()
        assert not crash, f"Crash detected after launching {app_name}: {crash}"

        safe_name = app_name.replace(" ", "_").lower()
        path = os.path.join(screenshot_dir, f"zswatch_{safe_name}.png")
        sim.screenshot(path)

        assert os.path.isfile(path), f"Screenshot not created at {path}"
        print(f"\nScreenshot saved: {path}")

    def test_app_close(self, sim, request):
        """Launch an application, close it, and verify clean shutdown."""
        app_name = request.config.getoption("--app") or "Calc"

        sim.shell_command(f"app launch {app_name}")
        time.sleep(2)
        crash = sim.has_crash()
        assert not crash, f"Crash after launching {app_name}: {crash}"

        sim.shell_command("app close")
        time.sleep(1)
        crash = sim.has_crash()
        assert not crash, f"Crash after closing {app_name}: {crash}"

        sim.shell_command("app state")

    def test_fitness_page_navigation(self, sim, tmp_path):
        sim.shell_command("app launch Fitness")
        time.sleep(2)
        today = tmp_path / "today.png"
        weekly = tmp_path / "weekly.png"
        returned = tmp_path / "returned.png"
        sim.screenshot(str(today))

        def swipe(points):
            sim.shell_command(f"touchdown {points[0]} 120")
            time.sleep(0.1)
            for x in points[1:]:
                sim.shell_command(f"touchmove {x} 120")
                time.sleep(0.1)
            sim.shell_command("touchup")
            time.sleep(1)

        def pixel_difference(first, second):
            result = subprocess.run(
                ["compare", "-metric", "AE", str(first), str(second), "null:"],
                capture_output=True, text=True,
            )
            assert result.returncode in (0, 1), result.stderr
            return int(result.stderr.strip())

        swipe([190, 160, 120, 80, 45])
        sim.screenshot(str(weekly))
        assert pixel_difference(today, weekly) > 1000
        pixels = subprocess.check_output(
            ["convert", str(weekly), "-format", "%[pixel:p{120,370}] %[pixel:p{120,330}]", "info:"],
            text=True,
        ).split()
        assert pixels[0] == pixels[1]

        sim.shell_command("touch 55 120")
        time.sleep(0.5)
        sim.screenshot(str(returned))
        assert pixel_difference(weekly, returned) == 0

        swipe([45, 80, 120, 160, 190])
        sim.screenshot(str(returned))
        assert pixel_difference(today, returned) == 0

        sim.shell_command("touch 120 218")
        time.sleep(1)
        sim.screenshot(str(returned))
        assert pixel_difference(today, returned) > 1000

        sim.shell_command("touch 120 218")
        time.sleep(1)
        sim.screenshot(str(returned))
        assert pixel_difference(today, returned) == 0
        assert not sim.has_crash(), sim.get_logs()
        sim.shell_command("app close")

    def test_fitness_current_hour_updates_on_reopen(self, sim, tmp_path):
        def command(text, expected):
            start = len(sim.get_shell_output())
            sim.shell_command(text)
            deadline = time.monotonic() + 3
            while time.monotonic() < deadline:
                output = sim.get_shell_output()[start:]
                if expected in output:
                    return
                if "command not found" in output and text == "fitness_test_checkpoint":
                    pytest.skip("Fitness checkpoint injection requires boards/test_mode.conf")
                time.sleep(0.05)
            pytest.fail(f"{text!r} did not produce {expected!r}: {output}")

        for hour, steps in ((10, 0), (11, 100), (12, 200)):
            command(f"event time {hour} 0", "Injected time:")
            command(f"event step {steps}", "Injected cumulative step count:")
            command("fitness_test_checkpoint", "Added test Fitness checkpoint")

        command("event time 12 30", "Injected time:")
        command("event step 266", "Injected cumulative step count:")
        sim.shell_command("app launch Fitness")
        time.sleep(1)
        before = tmp_path / "before.png"
        after = tmp_path / "after.png"
        sim.screenshot(str(before))

        command("event step 280", "Injected cumulative step count:")
        sim.shell_command("app close")
        time.sleep(0.5)
        sim.shell_command("app launch Fitness")
        time.sleep(1)
        sim.screenshot(str(after))

        result = subprocess.run(
            ["compare", "-metric", "AE",
             f"{before}[360x180+60+140]", f"{after}[360x180+60+140]", "null:"],
            capture_output=True, text=True,
        )
        assert result.returncode in (0, 1), result.stderr
        assert int(result.stderr.strip()) > 100
        assert not sim.has_crash(), sim.get_logs()
        sim.shell_command("app close")

    def test_fitness_reset_invalidates_hourly_history(self, sim):
        def command(text, expected):
            start = len(sim.get_shell_output())
            sim.shell_command(text)
            deadline = time.monotonic() + 3
            while time.monotonic() < deadline:
                output = sim.get_shell_output()[start:]
                if expected in output:
                    return output
                if "command not found" in output and text == "fitness_test_checkpoint":
                    pytest.skip("Fitness checkpoint injection requires boards/test_mode.conf")
                time.sleep(0.05)
            pytest.fail(f"{text!r} did not produce {expected!r}: {output}")

        command("event time 18 0", "Injected time:")
        command("event step 100", "Injected cumulative step count:")
        command("fitness_test_checkpoint", "Added test Fitness checkpoint")
        command("event time 18 30", "Injected time:")
        command("event step 150", "Injected cumulative step count:")
        command("steps test-sync-reset", "Test step reset applied")
        command("event step 166", "Injected cumulative step count:")
        assert "Hour 18: unknown" in command("fitness_test_hourly", "Hour 23:")
        command("fitness_test_reload", "Reloaded Fitness history")
        assert "Hour 18: unknown" in command("fitness_test_hourly", "Hour 23:")

        command("event time 19 0", "Injected time:")
        command("event step 200", "Injected cumulative step count:")
        command("fitness_test_checkpoint", "Added test Fitness checkpoint")
        command("event time 19 30", "Injected time:")
        command("event step 250", "Injected cumulative step count:")
        output = command("fitness_test_hourly", "Hour 23:")
        assert "Hour 18: unknown" in output
        assert "Hour 19: 50" in output


@pytest.mark.linux_only
class TestFitnessHourly:
    class History(ctypes.Structure):
        _fields_ = [
            ("checkpoints", ctypes.c_uint32 * 24),
            ("valid", ctypes.c_uint32),
            ("ambiguous", ctypes.c_uint32),
            ("reset_intervals", ctypes.c_uint32),
        ]

    @pytest.fixture(scope="class")
    @staticmethod
    def hourly(tmp_path_factory):
        source = Path(__file__).resolve().parents[1] / "src" / "applications" / "fitness" / "fitness_hourly.c"
        library = tmp_path_factory.mktemp("fitness_hourly") / "fitness_hourly.so"
        subprocess.run(
            ["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared",
             str(source), "-o", str(library)],
            check=True,
        )
        result = ctypes.CDLL(str(library))
        result.fitness_hourly_add.argtypes = [
            ctypes.POINTER(TestFitnessHourly.History), ctypes.c_uint8, ctypes.c_uint8,
            ctypes.c_uint8, ctypes.c_uint32,
        ]
        result.fitness_hourly_get.argtypes = [
            ctypes.POINTER(TestFitnessHourly.History), ctypes.c_uint8,
            ctypes.POINTER(ctypes.c_uint32),
            ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_bool),
        ]
        result.fitness_hourly_add_reset.argtypes = [
            ctypes.POINTER(TestFitnessHourly.History), ctypes.c_uint8, ctypes.c_uint8,
        ]
        result.fitness_hourly_add.restype = None
        result.fitness_hourly_get.restype = None
        result.fitness_hourly_add_reset.restype = None
        return result

    def test_completed_hours_and_known_zero(self, hourly):
        history = self.History()
        for hour, steps in [(0, 0), (1, 150), (2, 150), (3, 500)]:
            hourly.fitness_hourly_add(ctypes.byref(history), hour, 0, 0, steps)
        steps = (ctypes.c_uint32 * 24)()
        valid = (ctypes.c_bool * 24)()
        hourly.fitness_hourly_get(ctypes.byref(history), 2, None, steps, valid)
        assert list(steps[:2]) == [150, 0]
        assert list(valid) == [True, True] + [False] * 22

    def test_gaps_resets_and_duplicate_boundaries(self, hourly):
        history = self.History()
        for hour, minute, steps in [
            (1, 0, 100), (2, 1, 250), (3, 0, 30),
            (4, 2, 80), (5, 0, 100), (5, 0, 100),
            (6, 0, 200), (23, 59, 900),
        ]:
            hourly.fitness_hourly_add(ctypes.byref(history), hour, minute, 0, steps)
        steps = (ctypes.c_uint32 * 24)()
        valid = (ctypes.c_bool * 24)()
        hourly.fitness_hourly_get(ctypes.byref(history), 23, None, steps, valid)
        assert valid[1] and steps[1] == 150
        assert sum(valid) == 1

    def test_current_hour_uses_fresh_total_on_each_snapshot(self, hourly):
        history = self.History()
        hourly.fitness_hourly_add(ctypes.byref(history), 9, 0, 0, 100)
        steps = (ctypes.c_uint32 * 24)()
        valid = (ctypes.c_bool * 24)()

        for daily_total, expected in [(166, 66), (180, 80)]:
            total = ctypes.c_uint32(daily_total)
            hourly.fitness_hourly_get(ctypes.byref(history), 9, ctypes.byref(total), steps, valid)
            assert valid[9] and steps[9] == expected
            assert not any(valid[10:])

    def test_current_hour_requires_an_unambiguous_start(self, hourly):
        history = self.History()
        steps = (ctypes.c_uint32 * 24)()
        valid = (ctypes.c_bool * 24)()
        total = ctypes.c_uint32(66)

        hourly.fitness_hourly_get(ctypes.byref(history), 23, ctypes.byref(total), steps, valid)
        assert not valid[23]
        hourly.fitness_hourly_add(ctypes.byref(history), 23, 0, 0, 100)
        hourly.fitness_hourly_get(ctypes.byref(history), 23, ctypes.byref(total), steps, valid)
        assert not valid[23]
        total.value = 166
        hourly.fitness_hourly_get(ctypes.byref(history), 23, ctypes.byref(total), steps, valid)
        assert valid[23] and steps[23] == 66
        hourly.fitness_hourly_add(ctypes.byref(history), 23, 0, 1, 100)
        hourly.fitness_hourly_get(ctypes.byref(history), 23, ctypes.byref(total), steps, valid)
        assert not valid[23]

    @pytest.mark.parametrize("reset_minute, previous_valid", [(0, False), (1, False), (2, True), (30, True)])
    def test_reset_invalidates_affected_intervals(self, hourly, reset_minute, previous_valid):
        history = self.History()
        for hour, total in [(9, 0), (10, 100), (11, 200), (12, 250)]:
            hourly.fitness_hourly_add(ctypes.byref(history), hour, 0, 0, total)
        hourly.fitness_hourly_add_reset(ctypes.byref(history), 10, reset_minute)
        steps = (ctypes.c_uint32 * 24)()
        valid = (ctypes.c_bool * 24)()
        total = ctypes.c_uint32(225)

        hourly.fitness_hourly_get(ctypes.byref(history), 10, ctypes.byref(total), steps, valid)
        assert valid[9] == previous_valid
        assert not valid[10]
        hourly.fitness_hourly_get(ctypes.byref(history), 12, None, steps, valid)
        assert valid[9] == previous_valid
        assert not valid[10]
        assert valid[11] and steps[11] == 50


class _StepDate(ctypes.Structure):
    _fields_ = [("year", ctypes.c_uint16), ("month", ctypes.c_uint8), ("day", ctypes.c_uint8)]

    def as_tuple(self):
        return self.year, self.month, self.day


class _StepGoalState(ctypes.Structure):
    _fields_ = [("goal", ctypes.c_uint32), ("last_close", _StepDate), ("next_close", _StepDate)]


@pytest.mark.linux_only
class TestStepGoal:
    Date = _StepDate
    State = _StepGoalState
    IGNORED, HELD, EVALUATED = range(3)

    @pytest.fixture(scope="class")
    @staticmethod
    def goal(tmp_path_factory):
        src = Path(__file__).resolve().parents[1] / "src"
        library = tmp_path_factory.mktemp("step_goal") / "step_goal.so"
        subprocess.run(
            ["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared", f"-I{src}",
             str(src / "sensors" / "zsw_step_goal.c"), "-o", str(library)],
            check=True,
        )
        result = ctypes.CDLL(str(library))
        result.zsw_step_goal_is_valid.argtypes = [ctypes.c_uint32]
        result.zsw_step_goal_is_valid.restype = ctypes.c_bool
        result.zsw_step_goal_date_is_valid.argtypes = [TestStepGoal.Date]
        result.zsw_step_goal_date_is_valid.restype = ctypes.c_bool
        result.zsw_step_goal_next.argtypes = [ctypes.c_uint32, ctypes.c_uint32]
        result.zsw_step_goal_next.restype = ctypes.c_uint32
        result.zsw_step_goal_close.argtypes = [
            ctypes.POINTER(TestStepGoal.State), ctypes.c_uint32, TestStepGoal.Date, ctypes.c_bool,
            ctypes.POINTER(TestStepGoal.State),
        ]
        result.zsw_step_goal_close.restype = ctypes.c_int
        return result

    @classmethod
    def _state(cls, goal, last_close=(0, 0, 0), next_close=(0, 0, 0)):
        return cls.State(goal, cls.Date(*last_close), cls.Date(*next_close))

    def _close(self, goal, state, steps, date, clean_start):
        result = self.State()
        status = goal.zsw_step_goal_close(ctypes.byref(state), steps, self.Date(*date), clean_start,
                                          ctypes.byref(result))
        return status, (result.goal, result.last_close.as_tuple(), result.next_close.as_tuple())

    @pytest.mark.parametrize(
        "current, steps, expected",
        [
            (5000, 0, 5000), (5000, 499, 5000), (5000, 500, 4800), (5000, 3999, 4800),
            (5000, 4000, 5000), (5000, 4999, 5000), (5000, 5000, 5300), (5000, 0xFFFFFFFF, 5300),
            (5300, 4239, 5000), (5300, 4240, 5300), (4500, 4500, 4700), (4100, 0xFFFFFFFF, 4300),
            (3000, 500, 3000), (3100, 500, 3000), (19100, 19100, 20000), (20000, 25000, 20000),
            (0, 9000, 5000), (2900, 9000, 5000), (5050, 9000, 5000), (20100, 9000, 5000),
        ],
    )
    def test_next_goal(self, goal, current, steps, expected):
        assert goal.zsw_step_goal_next(current, steps) == expected

    def test_goal_returns_after_an_up_and_down_day(self, goal):
        assert goal.zsw_step_goal_next(5000, 5000) == 5300
        assert goal.zsw_step_goal_next(5300, 4239) == 5000

    @pytest.mark.parametrize(
        "value, valid",
        [(2900, False), (3000, True), (5050, False), (20000, True), (20100, False)],
    )
    def test_goal_validation(self, goal, value, valid):
        assert goal.zsw_step_goal_is_valid(value) == valid

    @pytest.mark.parametrize(
        "date, valid",
        [
            ((2024, 2, 29), True), ((2000, 2, 29), True), ((2023, 2, 29), False), ((2100, 2, 29), False),
            ((2026, 4, 30), True), ((2026, 4, 31), False), ((2026, 12, 31), True), ((2026, 0, 1), False),
            ((2026, 13, 1), False), ((2026, 1, 0), False), ((0, 1, 1), False),
        ],
    )
    def test_date_validation(self, goal, date, valid):
        assert goal.zsw_step_goal_date_is_valid(self.Date(*date)) == valid

    def test_first_close_only_starts_tracking(self, goal):
        status, result = self._close(goal, self._state(5000), 9000, (2026, 3, 1), True)
        assert status == self.HELD
        assert result == (5000, (2026, 3, 1), (2026, 3, 2))

    def test_consecutive_clean_close_adapts(self, goal):
        state = self._state(5000, (2026, 3, 1), (2026, 3, 2))
        status, result = self._close(goal, state, 9000, (2026, 3, 2), True)
        assert status == self.EVALUATED
        assert result == (5300, (2026, 3, 2), (2026, 3, 3))

    @pytest.mark.parametrize("date, clean_start", [((2026, 3, 2), False), ((2026, 3, 3), True)],
                             ids=["partial-day", "missed-day"])
    def test_partial_or_missed_day_holds(self, goal, date, clean_start):
        state = self._state(5000, (2026, 3, 1), (2026, 3, 2))
        status, result = self._close(goal, state, 9000, date, clean_start)
        assert status == self.HELD
        assert result[0] == 5000
        assert result[1] == date

    @pytest.mark.parametrize("date", [(2026, 3, 1), (2026, 2, 28), (2025, 12, 31), (2026, 2, 30), (0, 0, 0)],
                             ids=["duplicate", "older", "older-year", "invalid", "empty"])
    def test_duplicate_older_or_invalid_close_is_ignored(self, goal, date):
        state = self._state(5300, (2026, 3, 1), (2026, 3, 2))
        status, result = self._close(goal, state, 9000, date, True)
        assert status == self.IGNORED
        assert result == (5300, (2026, 3, 1), (0, 0, 0))

    @pytest.mark.parametrize(
        "date, following",
        [
            ((2026, 1, 31), (2026, 2, 1)), ((2026, 2, 28), (2026, 3, 1)), ((2024, 2, 28), (2024, 2, 29)),
            ((2024, 2, 29), (2024, 3, 1)), ((2100, 2, 28), (2100, 3, 1)), ((2026, 4, 30), (2026, 5, 1)),
            ((2026, 12, 31), (2027, 1, 1)),
        ],
    )
    def test_next_close_crosses_month_and_year(self, goal, date, following):
        status, result = self._close(goal, self._state(5000), 9000, date, True)
        assert status == self.HELD
        assert result[2] == following
        status, result = self._close(goal, self._state(5000, date, following), 9000, following, True)
        assert (status, result[0]) == (self.EVALUATED, 5300)


@pytest.mark.linux_only
class TestNativeFloorCounter:
    """Exercise pressure/step fusion with the Altimeter UI closed."""

    @pytest.fixture
    def sim(self, request):
        exe = _find_exe(request)
        if not exe:
            pytest.skip("No native_sim executable found (build or provide --exe-path)")

        device = NativeSimDevice(exe_path=exe)
        try:
            device.start()
            assert device.wait_for_log(BOOT_MARKER, timeout=BOOT_TIMEOUT), device.get_logs()
            yield device
        finally:
            device.stop()

    @staticmethod
    def _command(sim, command, pattern):
        start = len(sim.get_shell_output())
        sim.shell_command(command)
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            assert not sim.has_crash(), sim.get_logs()
            output = sim.get_shell_output()[start:]
            match = re.search(pattern, output)
            if match:
                return match
            time.sleep(0.05)
        pytest.fail(f"No response to {command!r}: {sim.get_shell_output()[start:]}")

    def _pressure(self, sim, pressure_hpa):
        self._command(sim, f"event pressure {pressure_hpa}", r"Injected pressure:")

    def _steps(self, sim, count, snapshot=False):
        suffix = " snapshot" if snapshot else ""
        self._command(sim, f"event step {count}{suffix}", r"Injected cumulative step count:")

    def _counts(self, sim):
        match = self._command(sim, "floors", r"Floors: up=(\d+) down=(\d+)")
        return int(match[1]), int(match[2])

    def _steps_count(self, sim):
        return self._command(
            sim,
            "steps",
            r"Daily steps: (\d+) \(reason=(restored|update|reset|reset_daily)"
            r"(?: closed_steps=(\d+) closed_date=(\d{4}-\d{2}-\d{2}))?\)",
        )

    def _wait_for_counts(self, sim, expected, timeout=3):
        deadline = time.monotonic() + timeout
        actual = None
        while time.monotonic() < deadline:
            actual = self._counts(sim)
            if actual == expected:
                return
            time.sleep(0.1)
        pytest.fail(f"Expected floors {expected}, got {actual}: {sim.get_logs()}")

    def test_step_counter_publishes_daily_total(self, sim):
        restored = self._steps_count(sim)
        assert restored.group(2) == "restored"
        baseline = int(restored.group(1))

        self._steps(sim, 100)
        assert int(self._steps_count(sim).group(1)) == baseline + 100

        self._steps(sim, 125, snapshot=True)
        assert int(self._steps_count(sim).group(1)) == baseline + 125

    def test_step_reset_event_clears_daily_total(self, sim):
        self._steps(sim, 100)
        assert int(self._steps_count(sim).group(1)) >= 100

        self._command(sim, "event step reset", r"Injected step reset")
        reset = self._steps_count(sim)
        assert (int(reset.group(1)), reset.group(2)) == (0, "reset")

        self._steps(sim, 30)
        updated = self._steps_count(sim)
        assert (int(updated.group(1)), updated.group(2)) == (30, "update")

    def test_reset_sync_without_notification_clears_daily_total(self, sim):
        self._command(sim, "steps restore 250 today", r"Step restore applied")
        self._steps(sim, 10)
        assert int(self._steps_count(sim).group(1)) == 260

        self._command(sim, "steps test-sync-reset", r"Test step reset applied")
        reset = self._steps_count(sim)
        assert (int(reset.group(1)), reset.group(2)) == (0, "reset")

        self._command(sim, "event step reset", r"Injected step reset")
        reset_again = self._steps_count(sim)
        assert (int(reset_again.group(1)), reset_again.group(2)) == (0, "reset")

    def test_daily_reset_publishes_closed_day_sample(self, sim):
        self._command(sim, "steps restore 300 today", r"Step restore applied")
        self._steps(sim, 25)

        self._command(sim, "steps test-daily-reset", r"Test step reset applied")
        reset = self._steps_count(sim)
        assert (int(reset.group(1)), reset.group(2), int(reset.group(3))) == (0, "reset_daily", 325)
        assert re.fullmatch(r"\d{4}-\d{2}-\d{2}", reset.group(4))

        self._steps(sim, 5)
        assert int(self._steps_count(sim).group(1)) == 5

    def test_step_reset_request_is_queued(self, sim):
        self._command(sim, "steps reset", r"Step counter reset queued")
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            if "IMU step counter reset failed" in sim.get_logs():
                return
            assert not sim.has_crash(), sim.get_logs()
            time.sleep(0.05)
        pytest.fail(f"Queued reset work did not run: {sim.get_logs()}")

    def test_step_counter_restore_date_handling(self, sim):
        self._command(sim, "steps restore 250 today", r"Step restore applied")
        restored = self._steps_count(sim)
        assert (int(restored.group(1)), restored.group(2)) == (250, "restored")

        self._steps(sim, 10)
        updated = self._steps_count(sim)
        assert (int(updated.group(1)), updated.group(2)) == (260, "update")

        self._command(sim, "steps restore 400 1900 1 1", r"Step restore applied")
        stale = self._steps_count(sim)
        assert (int(stale.group(1)), stale.group(2)) == (0, "restored")

        self._steps(sim, 20)
        updated = self._steps_count(sim)
        assert (int(updated.group(1)), updated.group(2)) == (20, "update")

    def test_default_enabled_starts_idle_without_fast_requests(self, sim):
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            status = self._command(
                sim,
                "floors",
                r"Floor counter: enabled=(yes|no) state=(STOPPED|IDLE|WAIT_BASELINE|TRACKING)",
            )
            requests = self._command(
                sim,
                "floors",
                r"Floor requests \(ownership, not hardware state\): pressure_fast=(yes|no) step_snapshots=(yes|no)",
            )
            if status.group(1) == "yes" and status.group(2) == "IDLE":
                assert requests.group(1) == "no"
                assert requests.group(2) == "no"
                return
            time.sleep(0.1)
        pytest.fail(f"Default floor counter did not reach idle: {sim.get_logs()}")

    @pytest.mark.parametrize(
        "direction,reset_counter",
        [(0, False), (1, False), (-1, False), (1, True)],
        ids=["flat", "up", "down", "up-after-reset"],
    )
    def test_floor_counts(self, sim, direction, reset_counter):
        assert self._counts(sim) == (0, 0)
        self._steps(sim, 100)
        self._pressure(sim, 1000)
        time.sleep(2)
        self._pressure(sim, 1000)

        count = 100
        if reset_counter:
            count = 0
            self._steps(sim, count)

        for sample in range(1, 5):
            time.sleep(1.3)
            height_m = direction * sample
            pressure_hpa = 1000 * math.exp(-height_m * 9.80665 / (287.05 * 288.15))
            self._pressure(sim, pressure_hpa)
            count += 10
            self._steps(sim, count)

        expected = (1, 0) if direction > 0 else (0, 1) if direction < 0 else (0, 0)
        assert self._counts(sim) == expected

    def test_snapshot_does_not_start_episode(self, sim):
        self._steps(sim, 100, snapshot=True)
        self._pressure(sim, 1000)
        time.sleep(2)
        self._pressure(sim, 1000)
        time.sleep(4.5)
        self._pressure(sim, 999.5)
        self._steps(sim, 110)
        assert self._counts(sim) == (0, 0)

    def test_invalid_pressure_is_ignored(self, sim):
        self._steps(sim, 100)
        self._pressure(sim, 1000)
        time.sleep(2)
        self._pressure(sim, 1000)
        for pressure in ("nan", "inf", "0", "-1"):
            self._pressure(sim, pressure)
            self._steps(sim, 110)
        assert self._counts(sim) == (0, 0)

    def test_event_time_rejects_invalid_seconds(self, sim):
        self._command(sim, "event time 12 0 60", r"Usage: event time")

    def test_daily_reset_without_pressure(self, sim):
        self._command(sim, "event time 12 0", r"Injected time: 12:00")
        self._steps(sim, 100)
        self._pressure(sim, 1000)
        time.sleep(2)
        self._pressure(sim, 1000)

        for sample in range(1, 5):
            time.sleep(1.3)
            pressure_hpa = 1000 * math.exp(-sample * 9.80665 / (287.05 * 288.15))
            self._pressure(sim, pressure_hpa)
            self._steps(sim, 100 + sample * 10)
        self._wait_for_counts(sim, (1, 0))

        self._command(sim, "event time 13 0", r"Injected time: 13:00")
        self._steps(sim, 140, snapshot=True)
        deadline = time.monotonic() + 11
        while time.monotonic() < deadline:
            assert self._counts(sim) == (1, 0), sim.get_logs()
            time.sleep(0.5)

        self._command(sim, "event time 23 59 58", r"Injected time: 23:59:58")
        self._wait_for_counts(sim, (0, 0), timeout=5)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            logs = sim.get_logs()
            if logs.count("IMU step counter reset failed") >= 1:
                break
            assert not sim.has_crash(), logs
            time.sleep(0.1)
        logs = sim.get_logs()
        # native_sim has no BMI270, so the reset fails and must keep the daily total.
        assert "IMU step counter reset failed" in logs, logs
        assert int(self._steps_count(sim).group(1)) == 140

        # Allow the callback's delayed re-registration to cross midnight.
        time.sleep(5)
        assert self._counts(sim) == (0, 0)

        self._steps(sim, 140)
        self._pressure(sim, 1000)
        time.sleep(2)
        self._pressure(sim, 1000)
        for sample in range(1, 5):
            time.sleep(1.3)
            pressure_hpa = 1000 * math.exp(-sample * 9.80665 / (287.05 * 288.15))
            self._pressure(sim, pressure_hpa)
            self._steps(sim, 140 + sample * 10)
        self._wait_for_counts(sim, (1, 0))

        self._command(sim, "event time 23 59 58", r"Injected time: 23:59:58")
        self._wait_for_counts(sim, (0, 0), timeout=5)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            logs = sim.get_logs()
            if logs.count("IMU step counter reset failed") >= 2:
                break
            assert not sim.has_crash(), logs
            time.sleep(0.1)
        logs = sim.get_logs()
        # native_sim has no BMI270, so the reset fails and must keep the daily total.
        assert logs.count("IMU step counter reset failed") >= 2, logs
        assert int(self._steps_count(sim).group(1)) == 180


@pytest.mark.linux_only
class TestNativeStepGoal:
    """Adaptive step goal in the step service. Each test starts with erased settings."""

    GOAL = r"Step goal: (\d+) \(last_close=(\S+) adapt_on=(\S+) storage=(ok|error)\)"

    @staticmethod
    def _start(request, flash_path=None):
        exe = _find_exe(request)
        if not exe:
            pytest.skip("No native_sim executable found (build or provide --exe-path)")
        device = NativeSimDevice(exe_path=exe, flash_path=flash_path)
        try:
            device.start()
            assert device.wait_for_log(BOOT_MARKER, timeout=BOOT_TIMEOUT), device.get_logs()
        except BaseException:
            device.stop()
            raise
        return device

    @pytest.fixture
    def sim(self, request):
        device = self._start(request)
        yield device
        device.stop()

    def _command(self, sim, command, pattern):
        return TestNativeFloorCounter._command(sim, command, pattern)

    def _goal(self, sim):
        match = self._command(sim, "steps goal", self.GOAL)
        return int(match[1]), match[2], match[3], match[4]

    def _close_day(self, sim, steps, date):
        self._command(sim, f"event step {steps}", r"Injected cumulative step count:")
        self._command(sim, f"steps test-daily-reset {date.replace('-', ' ')}", r"Test step reset applied")

    def _wait_for_log(self, sim, text, count=1):
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            logs = sim.get_logs()
            if logs.count(text) >= count:
                return
            assert not sim.has_crash(), logs
            time.sleep(0.05)
        pytest.fail(f"Missing {text!r}: {sim.get_logs()}")

    def test_goal_adapts_only_after_a_fully_tracked_day(self, sim):
        assert self._goal(sim) == (5000, "none", "none", "ok")

        # The boot day may be missing steps, so its close only starts tracking.
        self._close_day(sim, 9000, "2030-01-01")
        assert self._goal(sim) == (5000, "2030-01-01", "2030-01-02", "ok")

        self._close_day(sim, 5000, "2030-01-02")
        assert self._goal(sim) == (5300, "2030-01-02", "2030-01-03", "ok")

        self._close_day(sim, 4239, "2030-01-03")
        assert self._goal(sim)[0] == 5000

    def test_duplicate_older_and_invalid_closes_are_ignored(self, sim):
        self._close_day(sim, 9000, "2030-01-01")
        for date in ("2030-01-01", "2029-12-31", "2030-02-30", "2030-13-01"):
            self._close_day(sim, 9000, date)
            assert self._goal(sim) == (5000, "2030-01-01", "none", "ok")
            self._wait_for_log(sim, f"Step goal ignored close of {date}")

        # The ignored closes leave the next day ambiguous, so it only restarts tracking.
        self._close_day(sim, 9000, "2030-01-02")
        assert self._goal(sim) == (5000, "2030-01-02", "2030-01-03", "ok")
        self._close_day(sim, 9000, "2030-01-03")
        assert self._goal(sim)[0] == 5300

    @pytest.mark.parametrize(
        "command, response",
        [
            ("event step reset", r"Injected step reset"),
            ("steps test-sync-reset", r"Test step reset applied"),
            ("steps reset", r"Step counter reset queued"),
            ("steps restore 100 today", r"Step restore applied"),
        ],
        ids=["imu-reset", "sync-reset", "failed-reset", "restore"],
    )
    def test_reset_during_the_day_holds_the_goal(self, sim, command, response):
        self._close_day(sim, 9000, "2030-01-01")
        assert self._goal(sim)[2] == "2030-01-02"

        self._command(sim, command, response)
        if command == "steps reset":
            # native_sim has no BMI270, so the queued reset fails.
            self._wait_for_log(sim, "IMU step counter reset failed")
        assert self._goal(sim) == (5000, "2030-01-01", "none", "ok")

        self._close_day(sim, 9000, "2030-01-02")
        assert self._goal(sim) == (5000, "2030-01-02", "2030-01-03", "ok")
        self._close_day(sim, 9000, "2030-01-03")
        assert self._goal(sim)[0] == 5300

    def test_missed_day_holds_the_goal(self, sim):
        self._close_day(sim, 9000, "2030-01-01")
        self._close_day(sim, 9000, "2030-01-03")
        assert self._goal(sim) == (5000, "2030-01-03", "2030-01-04", "ok")

    def test_save_failure_keeps_the_goal(self, sim):
        self._close_day(sim, 9000, "2030-01-01")
        self._command(sim, "steps goal test-save-fail on", r"Step goal save failure on")
        self._close_day(sim, 9000, "2030-01-02")
        self._wait_for_log(sim, "Failed to save step goal, keeping 5000: -5")
        assert self._goal(sim) == (5000, "2030-01-02", "2030-01-03", "ok")

        self._command(sim, "steps goal test-save-fail off", r"Step goal save failure off")
        self._close_day(sim, 9000, "2030-01-03")
        assert self._goal(sim)[0] == 5300

    def test_unreadable_goal_is_not_overwritten(self, sim):
        self._command(sim, "steps goal test-corrupt", r"Malformed step goal stored")
        # Restoring re-runs the step service init, which reloads the stored goal.
        self._command(sim, "steps restore 0 today", r"Step restore applied")
        self._wait_for_log(sim, "Unreadable step goal kept in storage, using 5000: -22")
        assert self._goal(sim) == (5000, "none", "none", "error")

        self._command(sim, "steps goal test-set 6000", r"Failed to set step goal: -13")
        self._close_day(sim, 9000, "2030-01-01")
        self._close_day(sim, 9000, "2030-01-02")
        self._wait_for_log(sim, "Failed to save step goal, keeping 5000: -13", count=2)
        assert self._goal(sim) == (5000, "2030-01-02", "2030-01-03", "error")

    def test_reset_unreadable_goal(self, sim):
        self._command(sim, "steps goal test-corrupt", r"Malformed step goal stored")
        self._command(sim, "steps restore 0 today", r"Step restore applied")
        assert self._goal(sim) == (5000, "none", "none", "error")

        # An explicit reset replaces the unreadable record, so goal saves work again.
        self._command(sim, "steps goal reset", r"Step goal reset to 5000")
        assert self._goal(sim) == (5000, "none", "none", "ok")
        self._command(sim, "steps goal test-set 6000", r"Step goal set")
        self._command(sim, "steps restore 0 today", r"Step restore applied")
        assert self._goal(sim) == (6000, "none", "none", "ok")

    def test_failed_goal_reset_keeps_the_goal(self, sim):
        self._close_day(sim, 9000, "2030-01-01")
        self._close_day(sim, 9000, "2030-01-02")
        self._command(sim, "steps goal test-save-fail on", r"Step goal save failure on")
        self._command(sim, "steps goal reset", r"Failed to reset step goal: -5")
        self._wait_for_log(sim, "Failed to reset step goal, keeping 5300: -5")
        assert self._goal(sim) == (5300, "2030-01-02", "2030-01-03", "ok")

    def test_goal_reset_is_saved(self, request, tmp_path):
        flash_path = tmp_path / "flash.bin"
        sim = self._start(request, flash_path)
        try:
            self._close_day(sim, 9000, "2030-01-01")
            self._close_day(sim, 9000, "2030-01-02")
            # The close dates stay, so tonight's close still adapts the goal.
            self._command(sim, "steps goal reset", r"Step goal reset to 5000")
            assert self._goal(sim) == (5000, "2030-01-02", "2030-01-03", "ok")
        finally:
            sim.stop()

        sim = self._start(request, flash_path)
        try:
            assert self._goal(sim) == (5000, "2030-01-02", "none", "ok")
        finally:
            sim.stop()

    def test_goal_survives_restart(self, request, tmp_path):
        flash_path = tmp_path / "flash.bin"
        sim = self._start(request, flash_path)
        try:
            self._close_day(sim, 9000, "2030-01-01")
            self._close_day(sim, 9000, "2030-01-02")
            assert self._goal(sim) == (5300, "2030-01-02", "2030-01-03", "ok")
        finally:
            sim.stop()

        sim = self._start(request, flash_path)
        try:
            # A restart may lose steps, so the next close does not adapt the goal.
            assert self._goal(sim) == (5300, "2030-01-02", "none", "ok")
            self._close_day(sim, 1000, "2030-01-03")
            assert self._goal(sim) == (5300, "2030-01-03", "2030-01-04", "ok")
        finally:
            sim.stop()


# ── BLE tests ────────────────────────────────────────────────

@pytest.mark.linux_only
class TestNativeSimBLE:
    """BLE boot verification — requires BLEAK_ADAPTER env var."""

    @pytest.fixture(scope="class", autouse=True)
    def setup_ble(self, request):
        """Check for BLE adapter, disable it for Zephyr, re-enable on teardown."""
        adapter = os.environ.get("BLEAK_ADAPTER")
        if not adapter:
            pytest.skip("BLE tests require BLEAK_ADAPTER env var")

        subprocess.run(
            ["sudo", "hciconfig", adapter, "down"],
            capture_output=True,
        )
        time.sleep(2)

        yield

        # Re-enable adapter
        subprocess.run(["sudo", "hciconfig", adapter, "down"], capture_output=True)
        time.sleep(2)
        subprocess.run(["sudo", "hciconfig", adapter, "up"], capture_output=True)

    @pytest.fixture(scope="class")
    def sim(self, request):
        adapter = os.environ.get("BLEAK_ADAPTER", "hci0")
        exe = _find_exe(request)
        if not exe:
            pytest.skip("No native_sim executable found")

        device = NativeSimDevice(
            exe_path=exe,
            sudo=True,
            extra_args=[f"--bt-dev={adapter}"],
        )
        device.start()

        booted = device.wait_for_log("Disable Pairable", timeout=BOOT_TIMEOUT)
        if not booted:
            logs = device.get_logs()
            device.stop()
            pytest.fail(
                f"BLE boot failed within {BOOT_TIMEOUT}s.\n"
                f"Last 30 log lines:\n" + "\n".join(logs.splitlines()[-30:])
            )

        yield device
        device.stop()

    def test_boots_with_ble(self, sim):
        """Verify native_sim boots with BLE stack initialized."""
        logs = sim.get_logs()
        assert "Start Apple Media Service" in logs
        assert "Disable Pairable" in logs
        assert not sim.has_crash()
