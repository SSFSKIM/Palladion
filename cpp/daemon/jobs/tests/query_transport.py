"""The real transport distinguishes an absent selector, empty bytes and different cuts."""
from palladion.client import JobFailed
from session_helpers import finish_runtime, make_runtime, script, writes


def ask(cuts):
    def handler(call):
        for cut in cuts:
            call.query(read, "selected", selector=cut)
        return writes()
    return handler


read = b"x" * 15
body = script("states selected", f"serve {read.hex()} selected", "call 01")
rt = make_runtime()
try:
    for cuts in ((b"a", b"b"), (b"b", b"a"), (None, b"")):
        result = rt.client().call("test.session", body, deadline=60.0, on_call=ask(cuts))
        assert b"queries 2" in result.payload
    for cut in (None, b"", b"a"):
        try:
            rt.client().call("test.session", body, deadline=60.0, on_call=ask((cut, cut)))
        except JobFailed as error:
            identity = "(read, state)" if cut is None else "(read, state, selector)"
            assert f"query 1 repeats an earlier query's {identity} in call 1" in str(error), error
        else:
            raise AssertionError("session accepted a repeated identity")
finally:
    finish_runtime(rt)
