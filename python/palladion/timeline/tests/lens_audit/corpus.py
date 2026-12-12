"""The record run over the recorded cases (`listcensus.corpus`): installs the recorder
(`record.py`), then compiles every case as the census does. Usage: LENS_AUDIT_DIR=<dir>
python3 -m palladion.timeline.tests.lens_audit.corpus"""

from palladion.timeline.tests.lens_audit import record

if __name__ == "__main__":
    record.install()
    record.watch_lines()
    from palladion.timeline.tests.listcensus import corpus

    got = corpus.main()
    print({k: v for k, v in got.items() if isinstance(v, int)})
