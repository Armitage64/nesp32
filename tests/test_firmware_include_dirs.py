"""No component of this project names an ESP-IDF directory in its INCLUDE_DIRS.

ESP-IDF 6 checks, at configure time, which component each include
directory belongs to, and warns ("CMake Warning ... component_validation.cmake")
when a component's INCLUDE_DIRS or PRIV_INCLUDE_DIRS holds a directory that
is inside another ESP-IDF component. wolfssl's CMakeLists.txt once listed
"${IDF_PATH}/components/freertos/FreeRTOS-Kernel/include/freertos" there, and
every S3 build got a sixth warning that was ours (ESP-IDF 5.5 has no such
check). A directory like that is added after idf_component_register, with
target_include_directories. A directory outside every component, such as
third_party/wolfssl, is not warned about, and is allowed here.

Only the arguments of idf_component_register in each component's and main's
CMakeLists.txt are read. No ESP-IDF is needed to run this.
"""

import glob
import os
import re

import pytest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
FIRMWARE = os.path.join(ROOT, "firmware")

LISTS = [
    os.path.relpath(p, ROOT)
    for p in sorted(
        glob.glob(os.path.join(FIRMWARE, "components", "*", "CMakeLists.txt"))
        + [os.path.join(FIRMWARE, "main", "CMakeLists.txt")]
    )
]


def register_calls(text):
    """The text inside each idf_component_register( ... ), parentheses balanced."""
    calls = []
    for m in re.finditer(r"idf_component_register\s*\(", text):
        depth, i = 1, m.end()
        while i < len(text) and depth:
            depth += {"(": 1, ")": -1}.get(text[i], 0)
            i += 1
        calls.append(text[m.end():i - 1])
    return calls


def include_dir_args(text):
    """Every argument given after INCLUDE_DIRS or PRIV_INCLUDE_DIRS."""
    args = []
    for call in register_calls(text):
        call = re.sub(r"#[^\n]*", "", call)
        keyword = None
        for tok in re.findall(r'"[^"]*"|[^\s"]+', call):
            if re.fullmatch(r"[A-Z_]+", tok):
                keyword = tok
            elif keyword in ("INCLUDE_DIRS", "PRIV_INCLUDE_DIRS"):
                args.append(tok.strip('"'))
    return args


def esp_idf_dirs(text):
    return [a for a in include_dir_args(text) if "IDF_PATH" in a]


@pytest.mark.parametrize("path", LISTS)
def test_include_dirs_are_not_esp_idfs(path):
    with open(os.path.join(ROOT, path)) as f:
        bad = esp_idf_dirs(f.read())
    assert not bad, (
        f"{path}: {bad} is in another ESP-IDF component, and ESP-IDF 6 warns "
        "at configure time; add it with target_include_directories after "
        "idf_component_register instead"
    )


def test_the_check_sees_a_directory_of_esp_idf():
    bad = """
    idf_component_register(SRCS a.c
                           INCLUDE_DIRS "include" "${root}"
                                        "${IDF_PATH}/components/freertos/x"
                           REQUIRES freertos)
    """
    assert esp_idf_dirs(bad) == ["${IDF_PATH}/components/freertos/x"]
    priv = 'idf_component_register(PRIV_INCLUDE_DIRS "${IDF_PATH}/components/esp_wifi/src")'
    assert esp_idf_dirs(priv) == ["${IDF_PATH}/components/esp_wifi/src"]


def test_the_check_passes_what_does_not_warn():
    good = """
    idf_component_register(SRCS a.c INCLUDE_DIRS "include" "${root}"
                           REQUIRES freertos)  # ${IDF_PATH} in a comment
    target_include_directories(${COMPONENT_LIB} PUBLIC "${IDF_PATH}/x")
    """
    assert esp_idf_dirs(good) == []


def test_the_components_are_found():
    assert any("wolfssl" in p for p in LISTS) and any(p.endswith("main/CMakeLists.txt") for p in LISTS)
