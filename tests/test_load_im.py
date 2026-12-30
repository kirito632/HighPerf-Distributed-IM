import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent / "load"))

import load_im


def test_latency_reservoir_samples_entire_run(monkeypatch):
    monkeypatch.setattr(load_im, "LATENCY_SAMPLE_LIMIT", 2)
    monkeypatch.setattr(load_im.random, "randrange", lambda _count: 0)
    stats = load_im.Stats()

    stats.add_latency(1.0)
    stats.add_latency(2.0)
    stats.add_latency(3.0)

    assert stats.latency_count == 3
    assert stats.latencies == [3.0, 2.0]
    assert stats.latency_max == 3.0
