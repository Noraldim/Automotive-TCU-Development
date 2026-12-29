"""Collects test evidence. `pytest --evidence FILE` writes it as JSON for the reports."""
import datetime
import json
import platform
import subprocess

import pytest

from tools.bench.bench import Bench

RESULTS = {}


def pytest_addoption(parser):
    parser.addoption("--evidence", default=None, help="write measured values and verdicts to this file")


@pytest.fixture
def bench():
    return Bench()


@pytest.fixture
def measure(request):
    """measure(name, value, unit, lo=, hi=) records a value and checks it against its limits."""
    rec = request.node.stash.setdefault(KEY, [])

    def f(name, value, unit="", lo=None, hi=None):
        assert value is not None, f"{name}: event did not happen"
        ok = (lo is None or value >= lo) and (hi is None or value <= hi)
        rec.append(dict(name=name, value=round(value, 4) if isinstance(value, float) else value,
                        unit=unit, lo=lo, hi=hi, ok=ok))
        assert ok, f"{name} = {value} {unit}, limits [{lo}, {hi}]"
        return value
    return f


KEY = pytest.StashKey()


@pytest.hookimpl(hookwrapper=True)
def pytest_runtest_makereport(item, call):
    rep = (yield).get_result()
    if rep.when == "call" or (rep.when == "setup" and rep.outcome != "passed"):
        mark = item.get_closest_marker("dvp")
        doc = (item.function.__doc__ or "").strip()
        RESULTS[item.nodeid] = dict(
            dvp=mark.args[0] if mark else None, test=item.nodeid.split("/")[-1], title=" ".join(doc.split()),
            result=rep.outcome, duration=round(rep.duration, 3), measurements=item.stash.get(KEY, []),
            error=str(rep.longrepr)[-600:] if rep.failed else None)


def pytest_sessionfinish(session):
    out = session.config.getoption("--evidence")
    if not out:
        return
    gcc = subprocess.run(["gcc", "-dumpfullversion"], capture_output=True, text=True).stdout.strip()
    json.dump(dict(method="Software-in-the-loop (host build of the firmware, virtual time)",
                   date=datetime.datetime.now().isoformat(timespec="seconds"),
                   environment=f"{platform.system()} {platform.machine()}, gcc {gcc}, Python {platform.python_version()}",
                   tests=list(RESULTS.values())), open(out, "w"), indent=1)
