import os

import pytest

from d3dc import pipeline


def _job(args):
    n, marker = args
    if n == 2 and marker and not os.path.exists(marker):     # as if the system had ended it
        open(marker, "w").close()
        os._exit(1)
    if n < 0:
        os._exit(1)
    return n * 10


def test_goes_on_after_a_lost_process(tmp_path):
    marker = str(tmp_path / "lost")
    assert list(pipeline.pooled(_job, [(n, marker) for n in range(6)])) == [0, 10, 20, 30, 40, 50]
    assert os.path.exists(marker)


def test_gives_up_with_a_reason():
    with pytest.raises(MemoryError):
        list(pipeline.pooled(_job, [(0, ""), (-1, "")]))
