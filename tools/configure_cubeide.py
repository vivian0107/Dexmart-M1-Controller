#!/usr/bin/env python3
"""Apply M1 source selection after CubeMX generates the native CubeIDE project."""
from copy import deepcopy
from pathlib import Path
import re
import subprocess
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
PREFIX = "com.st.stm32cube.ide.mcu.gnu.managedbuild."
ADC_FILES = (
    "Inc/stm32g4xx_hal_adc.h", "Inc/stm32g4xx_hal_adc_ex.h",
    "Inc/stm32g4xx_ll_adc.h", "Src/stm32g4xx_hal_adc.c",
    "Src/stm32g4xx_hal_adc_ex.c",
)


def option(parent, suffix, value, kind="boolean"):
    superclass = PREFIX + suffix
    found = next((e for e in parent.findall("option") if e.get("superClass") == superclass), None)
    if found is None:
        found = ET.SubElement(parent, "option", id=superclass + ".m1",
                              superClass=superclass, valueType=kind)
    found.set("value", value)


def configure():
    path = ROOT / ".cproject"
    tree = ET.parse(path)
    settings = tree.getroot().find("storageModule[@moduleId='org.eclipse.cdt.core.settings']")
    configurations = settings.findall("cconfiguration")
    names = {c.find("storageModule[@moduleId='cdtBuildSystem']/configuration").get("name"): c
             for c in configurations}
    # ST's option detector expects one numeric suffix, rather than appended tags.
    if "Diagnostics" in names and names["Diagnostics"].get("id", "").endswith(".m1diag"):
        settings.remove(names.pop("Diagnostics"))
        configurations = settings.findall("cconfiguration")
    if "Diagnostics" not in names:
        diagnostic = deepcopy(names["Debug"])
        ids = {e.get("id"): e.get("id").rsplit(".", 1)[0] + "." + str(2000000000 + i)
               for i, e in enumerate(diagnostic.iter()) if e.get("id")}
        for old in list(ids):
            if old.endswith(".") and old[:-1] in ids:
                ids[old] = ids[old[:-1]] + "."
        for e in diagnostic.iter():
            for key, value in list(e.attrib.items()):
                if value in ids:
                    e.set(key, ids[value])
        diagnostic.find("storageModule[@moduleId='org.eclipse.cdt.core.settings']").set("name", "Diagnostics")
        cfg = diagnostic.find("storageModule[@moduleId='cdtBuildSystem']/configuration")
        cfg.set("name", "Diagnostics")
        cfg.set("artifactName", "M1CN016RE_Controller_diagnostics")
        cfg.find("folderInfo/toolChain/builder").set(
            "buildPath", "${workspace_loc:/M1CN016RE_Controller}/Diagnostics")
        settings.append(diagnostic)
        configurations.append(diagnostic)

    for number, c in enumerate(configurations):
        cfg = c.find("storageModule[@moduleId='cdtBuildSystem']/configuration")
        motion = cfg.get("name") in {"Debug", "Release"}
        cfg.set("description", "M1 motion; passive boot" if motion else "M1 read-only diagnostics")
        chain = cfg.find("folderInfo/toolChain")
        compiler = chain.find("tool[@superClass='" + PREFIX + "tool.c.compiler']")
        symbols = compiler.find("option[@superClass='" + PREFIX + "tool.c.compiler.option.definedsymbols']")
        for e in list(symbols):
            if e.get("value") in {"M1_MOTION_APPLICATION", "HAL_ADC_MODULE_ENABLED"}:
                symbols.remove(e)
        for symbol in (["M1_MOTION_APPLICATION"] if motion else []):
            ET.SubElement(symbols, "listOptionValue", builtIn="false", value=symbol)
        option(chain, "option.nanoscanffloat", str(motion).lower())
        option(chain, "option.converthex", "true")
        # CDT option identifiers must be unique across configurations.
        for i, e in enumerate(chain.findall("option")):
            if e.get("superClass") in {PREFIX + "option.nanoscanffloat", PREFIX + "option.converthex"}:
                e.set("id", e.get("superClass") + "." + str(1900000100 + number * 100 + i))
        sources = cfg.find("sourceEntries")
        sources.clear()
        excluded = (["Src/m1_diag_board.c", "Src/m1_diagnostics.c"] if motion else
                    ["Src/m1_motion_board.c", "Src/m1_motion.c"])
        excluded.append("Src/m1_gcc_runtime.c")  # CubeIDE links the GCC CRT.
        ET.SubElement(sources, "entry", flags="VALUE_WORKSPACE_PATH|RESOLVED", kind="sourcePath",
                      name="Core", excluding="|".join(excluded))
        for directory in ["Drivers/BSP/STM32G4xx_Nucleo", "Drivers/STM32G4xx_HAL_Driver/Src"]:
            ET.SubElement(sources, "entry", flags="VALUE_WORKSPACE_PATH|RESOLVED", kind="sourcePath",
                          name=directory, excluding="stm32g4xx_hal_msp_template.c|stm32g4xx_hal_timebase_tim_template.c")

    # CubeMX's "copy necessary libraries" drops ADC because A0 is user-managed.
    # Restore only the committed ADC dependencies; never replace existing files.
    for relative in ADC_FILES:
        target = ROOT / "Drivers/STM32G4xx_HAL_Driver" / relative
        if not target.exists():
            git_path = target.relative_to(ROOT).as_posix()
            data = subprocess.check_output(["git", "-c", f"safe.directory={ROOT.as_posix()}",
                                            "show", f"HEAD:{git_path}"], cwd=ROOT)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
    conf = ROOT / "Core/Inc/stm32g4xx_hal_conf.h"
    contents = conf.read_bytes()
    enabled = re.sub(rb"(?m)^[ \t]*/\*#define HAL_ADC_MODULE_ENABLED[ \t]*\*/",
                     b"#define HAL_ADC_MODULE_ENABLED", contents)
    if enabled != contents:
        conf.write_bytes(enabled)
    ET.indent(tree, space="\t")
    path.write_text('<?xml version="1.0" encoding="UTF-8" standalone="no"?>\n<?fileVersion 4.0.0?>' +
                    ET.tostring(tree.getroot(), encoding="unicode") + "\n", encoding="utf-8")
    launch_path = ROOT / "M1CAN Bench Debug.launch"
    if launch_path.exists():
        launch = ET.parse(launch_path)
        debug = next(c for c in tree.getroot().iter("configuration") if c.get("name") == "Debug")
        for entry in launch.getroot():
            if entry.get("key") == "org.eclipse.cdt.launch.PROJECT_BUILD_CONFIG_ID_ATTR":
                entry.set("value", debug.get("id"))
        ET.indent(launch, space="    ")
        launch.write(launch_path, encoding="UTF-8", xml_declaration=True)
    print("CubeIDE: Debug/Release = motion; Diagnostics = read-only; HEX output enabled.")


if __name__ == "__main__":
    configure()
