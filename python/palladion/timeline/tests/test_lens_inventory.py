"""The audit should catch a new reader even if no recorded scene exercises it."""

from .lens_audit.inventory import candidates


def test_unobserved_reader_including_a_private_list_lookup_is_visible_to_the_audit():
    source = """class Reader:
    def _plan(self, compiler):
        for member in self.subject.get_family():
            if getattr(member, "_submobjects", ()):
                return family_nodes([member], "plan")
        return self.subject.__dict__.get("_submobjects", ())
"""
    assert list(candidates(source, "extra.py")) == [
        ("extra.py:3", "Reader._plan", "get_family"),
        ("extra.py:4", "Reader._plan", "_submobjects"),
        ("extra.py:5", "Reader._plan", "family_nodes"),
        ("extra.py:6", "Reader._plan", "_submobjects"),
    ]
