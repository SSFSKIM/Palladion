"""The SDK imports from the source tree, beside C6's materializer once it lands."""

import importlib
import importlib.util

import pytest


@pytest.mark.parametrize("name", ["palladion", "palladion.ir", "palladion.expr", "palladion.core", "palladion.client"])
def test_sdk_packages_import(name):
    assert importlib.import_module(name).__doc__


def test_materializer_formats_importable_side_by_side():
    if importlib.util.find_spec("palladion_materializer") is None:
        pytest.skip("C6's palladion_materializer is not on this tree yet")
    importlib.import_module("palladion_materializer.formats")
