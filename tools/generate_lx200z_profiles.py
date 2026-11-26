#!/usr/bin/env python3
"""Generate QLC+ and dot2 fixture definitions for the Luxibel LX200Z."""

from pathlib import Path
import zipfile
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "fixtures" / "Luxibel-LX200Z"

# QLC+ modes refer to channel names and number DMX slots from zero.
MODES = {
    "15 DMX": [
        "Pan", "Tilt", "P/T Speed", "Shutter Function", "Shutter", "Dimmer",
        "Colour Function", "Virtual Colour 1", "Virtual Colour 2", "Red",
        "Green", "Blue", "White", "Zoom", "Control",
    ],
    "17 DMX": [
        "Pan", "Pan fine", "Tilt", "Tilt fine", "P/T Speed",
        "Shutter Function", "Shutter", "Dimmer", "Colour Function",
        "Virtual Colour 1", "Virtual Colour 2", "Red", "Green", "Blue",
        "White", "Zoom", "Control",
    ],
    "24 DMX": [
        "Pan", "Pan fine", "Tilt", "Tilt fine", "P/T Speed", "P/T Function",
        "Shutter Function", "Shutter", "Dimmer", "Dimmer fine",
        "Colour Function", "Virtual Colour 1", "Virtual Colour 2", "Red",
        "Red fine", "Green", "Green fine", "Blue", "Blue fine", "White",
        "White fine", "Zoom", "Zoom fine", "Control",
    ],
}

# MA dot2 imports a separate XML fixture type for each footprint.
DOT2_MODES = {
    "15 DMX": [
        ("Pan", 1), ("Tilt", 2), ("P/T Speed", 3),
        ("Shutter Function", 4), ("Shutter", 5), ("Dimmer", 6),
        ("Colour Function", 7), ("Virtual Colour 1", 8),
        ("Virtual Colour 2", 9), ("Red", 10), ("Green", 11),
        ("Blue", 12), ("White", 13), ("Zoom", 14), ("Control", 15),
    ],
    "17 DMX": [
        ("Pan", 1, 2), ("Tilt", 3, 4), ("P/T Speed", 5),
        ("Shutter Function", 6), ("Shutter", 7), ("Dimmer", 8),
        ("Colour Function", 9), ("Virtual Colour 1", 10),
        ("Virtual Colour 2", 11), ("Red", 12), ("Green", 13),
        ("Blue", 14), ("White", 15), ("Zoom", 16), ("Control", 17),
    ],
    "24 DMX": [
        ("Pan", 1, 2), ("Tilt", 3, 4), ("P/T Speed", 5),
        ("P/T Function", 6), ("Shutter Function", 7), ("Shutter", 8),
        ("Dimmer", 9, 10), ("Colour Function", 11),
        ("Virtual Colour 1", 12), ("Virtual Colour 2", 13),
        ("Red", 14, 15), ("Green", 16, 17), ("Blue", 18, 19),
        ("White", 20, 21), ("Zoom", 22, 23), ("Control", 24),
    ],
}

CHANNELS = {
    "Pan": ("PositionPan", 128, "Pan", None),
    "Pan fine": ("PositionPanFine", 0, "Pan", None),
    "Tilt": ("PositionTilt", 128, "Tilt", None),
    "Tilt fine": ("PositionTiltFine", 0, "Tilt", None),
    "P/T Speed": ("SpeedPanTiltFastSlow", 0, "Speed", None),
    "P/T Function": (None, 0, "Speed", [
        (0, 31, "Normal"),
        (32, 255, "Move in dark"),
    ]),
    "Shutter Function": (None, 0, "Shutter", [
        (0, 15, "Normal shutter functions"),
        (16, 31, "Pulse effect forward"),
        (32, 47, "Pulse effect reverse"),
        (48, 63, "Random strobe"),
        (64, 255, "No function"),
    ]),
    "Shutter": (None, 255, "Shutter", [
        (0, 31, "Closed", "ShutterClose"),
        (32, 223, "Strobe speed slow to fast", "StrobeSlowToFast"),
        (224, 255, "Open", "ShutterOpen"),
    ]),
    "Dimmer": ("IntensityMasterDimmer", 0, "Intensity", None),
    "Dimmer fine": ("IntensityMasterDimmerFine", 0, "Intensity", None),
    "Colour Function": ("ColorMacro", 0, "Colour", [
        (0, 15, "No function"),
        (16, 31, "CTC function"),
        (32, 47, "Spin clockwise"),
        (48, 63, "Spin counter-clockwise"),
        (64, 79, "Continuous"),
        (80, 111, "Colour bounce"),
        (112, 255, "No function"),
    ]),
    "Virtual Colour 1": ("ColorMacro", 0, "Colour", [
        (0, 0, "Black", None, "#000000"),
        (1, 1, "Red", None, "#ff0000"),
        (2, 2, "Green", None, "#00ff00"),
        (3, 3, "Blue", None, "#0000ff"),
        (4, 45, "Virtual colour / CTO range"),
        (46, 87, "Virtual colour / CTO range"),
        (88, 129, "Virtual colour / CTO range"),
        (130, 171, "Virtual colour / CTO range"),
        (172, 213, "Virtual colour / CTO range"),
        (214, 223, "Virtual colour / CTO range"),
        (224, 231, "White 3200K"),
        (232, 239, "White 4200K"),
        (240, 247, "White 5600K"),
        (248, 255, "White 8000K"),
    ]),
    "Virtual Colour 2": ("ColorMacro", 0, "Colour", [
        (0, 0, "Black", None, "#000000"),
        (1, 1, "Red", None, "#ff0000"),
        (2, 2, "Green", None, "#00ff00"),
        (3, 3, "Blue", None, "#0000ff"),
        (4, 255, "Virtual colour index"),
    ]),
    "Red": ("IntensityRed", 0, "Colour", None),
    "Red fine": ("IntensityRedFine", 0, "Colour", None),
    "Green": ("IntensityGreen", 0, "Colour", None),
    "Green fine": ("IntensityGreenFine", 0, "Colour", None),
    "Blue": ("IntensityBlue", 0, "Colour", None),
    "Blue fine": ("IntensityBlueFine", 0, "Colour", None),
    "White": ("IntensityWhite", 0, "Colour", None),
    "White fine": ("IntensityWhiteFine", 0, "Colour", None),
    "Zoom": ("BeamZoomSmallBig", 128, "Beam", None),
    "Zoom fine": ("BeamZoomFine", 0, "Beam", None),
    "Control": (None, 0, "Maintenance", [
        (0, 7, "Normal"),
        (8, 15, "Reset all", "ResetAll"),
        (16, 23, "Reset pan/tilt", "ResetPanTilt"),
        (24, 47, "No function"),
        (48, 55, "Reset other"),
        (56, 63, "Display off"),
        (64, 71, "Display on"),
        (72, 87, "No function"),
        (88, 95, "Hibernate"),
        (96, 255, "No function"),
    ]),
}


def add_text(parent, tag, text, attrs=None):
    node = ET.SubElement(parent, tag, attrs or {})
    node.text = text
    return node


def write_qlc():
    ns = "http://www.qlcplus.org/FixtureDefinition"
    ET.register_namespace("", ns)
    root = ET.Element(f"{{{ns}}}FixtureDefinition")
    creator = ET.SubElement(root, f"{{{ns}}}Creator")
    add_text(creator, f"{{{ns}}}Name", "Q Light Controller Plus")
    add_text(creator, f"{{{ns}}}Version", "4.12+")
    add_text(creator, f"{{{ns}}}Author", "Generated from supplied LX200Z D4 and manual")
    add_text(root, f"{{{ns}}}Manufacturer", "Luxibel")
    add_text(root, f"{{{ns}}}Model", "LX200Z")
    add_text(root, f"{{{ns}}}Type", "Moving Head")

    for name, (preset, default, group, capabilities) in CHANNELS.items():
        attrs = {"Name": name, "Default": str(default)}
        if preset:
            attrs["Preset"] = preset
        channel = ET.SubElement(root, f"{{{ns}}}Channel", attrs)
        if group:
            ET.SubElement(channel, f"{{{ns}}}Group", {"Byte": "0"}).text = group
        color_name = {
            "Red": "Red", "Red fine": "Red", "Green": "Green",
            "Green fine": "Green", "Blue": "Blue", "Blue fine": "Blue",
            "White": "White", "White fine": "White",
        }.get(name)
        if color_name:
            add_text(channel, f"{{{ns}}}Colour", color_name)
        for cap in capabilities or []:
            low, high, label, *extra = cap
            cap_attrs = {"Min": str(low), "Max": str(high)}
            if extra and extra[0]:
                cap_attrs["Preset"] = extra[0]
            if len(extra) > 1 and extra[1]:
                cap_attrs["Color"] = extra[1]
            add_text(channel, f"{{{ns}}}Capability", label, cap_attrs)

    for mode_name, channel_names in MODES.items():
        mode = ET.SubElement(root, f"{{{ns}}}Mode", {"Name": mode_name})
        for slot, channel_name in enumerate(channel_names):
            add_text(mode, f"{{{ns}}}Channel", channel_name, {"Number": str(slot)})

    physical = ET.SubElement(root, f"{{{ns}}}Physical")
    ET.SubElement(physical, f"{{{ns}}}Bulb", {
        "Type": "7 x 10 W RGBW LED", "Lumens": "0", "ColourTemperature": "0"})
    ET.SubElement(physical, f"{{{ns}}}Dimensions", {
        "Weight": "6", "Width": "244", "Height": "179", "Depth": "322"})
    ET.SubElement(physical, f"{{{ns}}}Lens", {
        "Name": "Motorized zoom", "DegreesMin": "8", "DegreesMax": "36"})
    ET.SubElement(physical, f"{{{ns}}}Focus", {
        "Type": "Head", "PanMax": "540", "TiltMax": "256"})
    ET.SubElement(physical, f"{{{ns}}}Technical", {
        "PowerConsumption": "130", "DmxConnector": "3-pin"})

    ET.indent(root, space=" ")
    destination = OUT / "qlcplus" / "Luxibel-LX200Z.qxf"
    destination.parent.mkdir(parents=True, exist_ok=True)
    payload = ET.tostring(root, encoding="UTF-8")
    destination.write_bytes(
        b'<?xml version="1.0" encoding="UTF-8"?>\n'
        b'<!DOCTYPE FixtureDefinition>\n' + payload
    )
    return destination


MA_TYPES = {
    "Pan": ("PAN", "POSITION", "POSITION", "PAN", "ff0000"),
    "Tilt": ("TILT", "POSITION", "POSITION", "TILT", "00ff00"),
    "P/T Speed": ("POSITIONMSPEED", "MSPEED", "CONTROL", "POSITIONMSPEEDTIME", None),
    "P/T Function": ("FUNCTION", "CONTROL", "CONTROL", "FUNCTION", None),
    "Shutter Function": ("FUNCTION", "CONTROL", "CONTROL", "FUNCTION", None),
    "Shutter": ("SHUTTER", "SHUTTER", "BEAM", "SHUTTER", None),
    "Dimmer": ("DIM", "DIMMER", "DIMMER", "DIM", None),
    "Colour Function": ("COLORMACROS", "COLORALL", "COLOR", "COLORMACROS", None),
    "Virtual Colour 1": ("COLOR1", "COLOR1", "COLOR", "COLOR1", "ffffff"),
    "Virtual Colour 2": ("COLOR2", "COLOR2", "COLOR", "COLOR2", "ffffff"),
    "Red": ("COLORRGB1", "COLORRGB", "COLOR", "COLORRGB1", "ff0000"),
    "Green": ("COLORRGB2", "COLORRGB", "COLOR", "COLORRGB2", "00ff00"),
    "Blue": ("COLORRGB3", "COLORRGB", "COLOR", "COLORRGB3", "0000ff"),
    "White": ("COLORRGB5", "COLORRGB", "COLOR", "COLORRGB5", "ffffff"),
    "Zoom": ("ZOOM", "FOCUS", "FOCUS", "ZOOM", None),
    "Control": ("FUNCTION", "CONTROL", "CONTROL", "FUNCTION", None),
}

MA_SETS = {
    "P/T Function": [
        (0, 31, "Normal"), (32, 255, "Move in dark"),
    ],
    "Shutter Function": [
        (0, 15, "Normal shutter"), (16, 31, "Pulse forward"),
        (32, 47, "Pulse reverse"), (48, 63, "Random strobe"),
        (64, 255, "No function"),
    ],
    "Shutter": [
        (0, 31, "Closed"), (32, 223, "Strobe slow to fast"),
        (224, 255, "Open"),
    ],
    "Colour Function": [
        (0, 15, "No function"), (16, 31, "CTC"),
        (32, 47, "Spin CW"), (48, 63, "Spin CCW"),
        (64, 79, "Continuous"), (80, 111, "Colour bounce"),
        (112, 255, "No function"),
    ],
    "Virtual Colour 1": [
        (0, 0, "Black"), (1, 1, "Red"), (2, 2, "Green"), (3, 3, "Blue"),
        (4, 223, "CTO / virtual colour index"),
        (224, 231, "White 3200K"), (232, 239, "White 4200K"),
        (240, 247, "White 5600K"), (248, 255, "White 8000K"),
    ],
    "Virtual Colour 2": [
        (0, 0, "Black"), (1, 1, "Red"), (2, 2, "Green"), (3, 3, "Blue"),
        (4, 255, "Virtual colour index"),
    ],
    "Control": [
        (0, 7, "Normal"), (8, 15, "Reset all"), (16, 23, "Reset P/T"),
        (24, 47, "No function"), (48, 55, "Reset other"),
        (56, 63, "Display off"), (64, 71, "Display on"),
        (72, 87, "No function"), (88, 95, "Hibernate"),
        (96, 255, "No function"),
    ],
}


def ma_channel(module, index, name, coarse, fine=None):
    attr, feature, preset, subattribute, color = MA_TYPES[name]
    attrs = {
        "index": str(index), "attribute": attr, "feature": feature,
        "preset": preset, "coarse": str(coarse),
    }
    if fine is not None:
        attrs["fine"] = str(fine)
    default = {
        "Pan": "32768" if fine else "128",
        "Tilt": "32768" if fine else "128",
        "Dimmer": "0", "Red": "0", "Green": "0", "Blue": "0",
        "White": "0", "Zoom": "32768" if fine else "128",
    }.get(name)
    if default is not None:
        attrs["default"] = default
    if color:
        attrs["color"] = color
    ctype = ET.SubElement(module, "ChannelType", attrs)

    if name == "Pan":
        sets = [(0, 0, "Min"), (65535 if fine else 255, 65535 if fine else 255, "Max")]
        ma_function_for(ctype, name, sets, ("-270", "270"))
    elif name == "Tilt":
        sets = [(0, 0, "Min"), (65535 if fine else 255, 65535 if fine else 255, "Max")]
        ma_function_for(ctype, name, sets, ("-128", "128"))
    elif name == "Zoom":
        sets = [(0, 0, "Narrow"), (65535 if fine else 255, 65535 if fine else 255, "Wide")]
        ma_function_for(ctype, name, sets, ("8", "36"))
    elif name == "P/T Speed":
        ma_function_for(ctype, name, [(0, 0, "Fast"), (255, 255, "Slow")], ("0", "1"))
    else:
        sets = MA_SETS.get(name)
        max_value = 65535 if fine else 255
        if sets is None:
            sets = [(0, 0, "Min"), (max_value, max_value, "Max")]
        ma_function_for(ctype, name, sets)
    return ctype


def ma_function_for(ctype, name, sets, physical=None):
    attr, feature, preset, subattribute, _ = MA_TYPES[name]
    fn = ET.SubElement(ctype, "ChannelFunction", {
        "index": "0", "from": "0", "to": "100",
        "min_dmx_24": "0", "max_dmx_24": "16777215",
        "subattribute": subattribute, "attribute": attr,
        "feature": feature, "preset": preset,
        **({"physfrom": physical[0], "physto": physical[1]} if physical else {}),
    })
    for i, item in enumerate(sets):
        lo, hi, label = item
        ET.SubElement(fn, "ChannelSet", {
            "index": str(i), "name": label,
            "from_dmx": str(lo), "to_dmx": str(hi),
        })


def write_dot2():
    destinations = []
    for mode_index, (mode_name, channels) in enumerate(DOT2_MODES.items()):
        root = ET.Element("MA", {
            "xmlns:xml": "http://www.w3.org/XML/1998/namespace",
            "major_vers": "3", "minor_vers": "2", "stream_vers": "2",
        })
        ET.SubElement(root, "Info", {
            "datetime": "2026-01-01T00:00:00", "showfile": "ma fixture builder",
        })
        fixture = ET.SubElement(root, "FixtureType", {
            "index": "0", "name": "LX200Z", "mode": mode_name,
        })
        info = ET.SubElement(fixture, "InfoItems")
        add_text(info, "Info", "Luxibel LX200Z profile generated from supplied D4 file and manufacturer DMX chart.")
        add_text(fixture, "short_name", f"LX200Z{mode_name[:2]}")
        add_text(fixture, "manufacturer", "Luxibel")
        add_text(fixture, "short_manufacturer", "Luxibel")

        modules = ET.SubElement(fixture, "Modules", {"index": "0"})
        module = ET.SubElement(modules, "Module", {
            "index": "0", "name": "LX200Z", "class": "Headmover",
            "beamtype": "Wash", "beam_angle": "8", "beam_intensity": "10000",
        })
        body = ET.SubElement(module, "Body")
        ET.SubElement(body, "Size", {"x": "0.244", "y": "0.179", "z": "0.322"})

        for idx, channel_map in enumerate(channels):
            name, coarse, *rest = channel_map
            fine = rest[0] if rest else None
            ma_channel(module, idx, name, coarse, fine)

        instances = ET.SubElement(fixture, "Instances", {"index": "1"})
        ET.SubElement(instances, "Instance", {
            "index": "0", "patch": "1", "module_index": "0",
        })
        ET.SubElement(fixture, "Wheels", {"index": "0"})
        ET.SubElement(fixture, "FixtureMacroCollect", {"index": "0"})

        ET.indent(root, space="  ")
        mode_token = mode_name.split()[0]
        dest = OUT / "dot2" / f"Luxibel@LX200Z@{mode_token}CH.xml"
        dest.parent.mkdir(parents=True, exist_ok=True)
        ET.ElementTree(root).write(dest, encoding="UTF-8", xml_declaration=True)
        destinations.append(dest)

    archive = OUT / "dot2" / "Luxibel-LX200Z-dot2-modes.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as zf:
        for path in destinations:
            zf.write(path, path.name)
    return destinations + [archive]


def main():
    qxf = write_qlc()
    dot2 = write_dot2()
    print(qxf)
    for path in dot2:
        print(path)


if __name__ == "__main__":
    main()
