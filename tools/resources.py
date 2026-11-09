#!/usr/bin/env python3
"""Generate a separate manager's PluginApp resources, without changing NbtAad."""
from pathlib import Path
import zipfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "lab" / "NpmManager"
OUT.mkdir(parents=True, exist_ok=True)
buttons = ["Scan USB / refresh", "Next plugin", "Install / update", "Adopt existing Android Auto",
           "Enable", "Disable", "Remove (keep settings)", "Roll back", "Confirm (vehicle parked)", "Recover interrupted operation"]
root = ET.Element("pluginApps")
app = ET.SubElement(root, "pluginApp", applicationType="Custom", applicationWeight="190", entryButtonFocusID="32754",
                    insertAfterFocusID="2270", insertStateID="20", text="Plugin Manager")
ET.SubElement(app, "entryButton", action="5", id="1", model="3", imageModel="4")
actions = ET.SubElement(app, "actions")
ET.SubElement(actions, "hmiAction", id="5", target="10")
models = ET.SubElement(app, "models")
ET.SubElement(models, "textIdModel", id="3", textId="1")
ET.SubElement(models, "imageIdModel", id="4", imageId="55001")
for i in (11, 12, 13): ET.SubElement(models, "raStringModel", id=str(i))
states = ET.SubElement(app, "hmiStates")
state = ET.SubElement(states, "hmiState", id="10", text="Plugin Manager", textModel="3")
components = ET.SubElement(state, "components")
for i in (11, 12, 13): ET.SubElement(components, "label", id=str(100+i), model=str(i))
for i, label in enumerate(buttons):
    ET.SubElement(actions, "raAction", id=str(21+i))
    ET.SubElement(models, "textIdModel", id=str(41+i), textId=str(21+i))
    ET.SubElement(components, "button", action=str(21+i), id=str(61+i), model=str(41+i), text=label)
ET.indent(root)
(OUT / "NpmManager.xml").write_bytes(ET.tostring(root, encoding="utf-8", xml_declaration=True))
(OUT / "NpmManager.manifest").write_text('''<?xml version="1.0" encoding="utf-8"?>
<plugin><name>NpmManager</name><type>App</type><file>{pluginDir}/NpmManager</file>
<config><autoStart>no</autoStart><dependencies><pluginAppConnector><type>Etch</type><id>210</id><asyncCallbacks>yes</asyncCallbacks></pluginAppConnector></dependencies>
<parameters><DescFile>{pluginDir}/NpmManager.xml</DescFile><TextDBFile>{pluginDir}/NpmManager_ALL_Texts.zip</TextDBFile><ImageDBFile>{pluginDir}/NpmManager_ALL_Images.zip</ImageDBFile></parameters></config></plugin>
''', encoding="utf-8")
with zipfile.ZipFile(OUT / "NpmManager_ALL_Texts.zip", "w") as z:
    for lang in ("en-UK", "en-US", "de", "es-ES", "es-US", "fr-FR", "fr-CA", "it", "pt", "ru"):
        text = "100000=" + lang + "\n1=Plugin Manager\n"
        text += "".join(f"{21+i}={label}\n" for i, label in enumerate(buttons))
        info = zipfile.ZipInfo(lang + ".txt", (2026, 1, 1, 0, 0, 0))
        info.compress_type = zipfile.ZIP_DEFLATED
        z.writestr(info, text.encode("utf-8"))
# Existing project artwork is reused without modification; replace in a future UI pass.
with zipfile.ZipFile(OUT / "NpmManager_ALL_Images.zip", "w", zipfile.ZIP_DEFLATED) as z:
    z.write(ROOT / "assets" / "menu.png", "55001.png")
print(OUT)
