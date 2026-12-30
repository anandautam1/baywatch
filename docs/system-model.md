# System model (SysML v2)

The system and a typical garage installation are described in
**SysML v2** textual notation in
[`docs/model/baywatch.sysml`](https://github.com/anandautam1/baywatch/blob/main/docs/model/baywatch.sysml).
That file is the source of truth for the diagrams on this page. They are
drawn from it by the official SysML v2 Pilot Implementation, so the
pictures cannot drift from the model. Why SysML v2 and this renderer:
{doc}`decisions/0015-sysml-v2-model`.

The model has seven packages:

| Package | What it holds |
|---|---|
| `Ports` | What flows between parts: USB power, Wi-Fi, camera bus, GPIO, Grove, light, button, magnet |
| `Hardware` | ESP32, OV2640, status LED, USB-UART bridge, the M5Cam that contains them, charger, router, phone |
| `Garage` | The bay, car, door, opener, and `TypicalGarage`: how everything is installed and connected |
| `Software` | Firmware parts, the motion detector state machine, the per-frame action flow |
| `Desk` | Baywatch Desk: the Linak desk, the hub, its firmware and the move state machine ({doc}`desk`) |
| `Requirements` | What the system shall do, with `satisfy` links to the parts that do it |
| `PlannedDoorControl` | Not built: garage door control on a separate board ({doc}`decisions/0013-garage-control-on-a-separate-board`) |

**How to read the diagrams:** rounded boxes are parts (`name: Type`). Small
squares on their edges are ports, and a `~` means the port is the conjugate,
the receiving end. A line between ports is a connection. A line marked `=` is
a binding: the outer port *is* the inner one. A `^` in front of a name means
it is inherited from the part's definition. Notes with `@` are the model's
`doc` comments.
Click a diagram to open it full size.

## Typical garage setup

The M5Cam sits high on the back wall of the garage, looking at the bay and
the door. A USB charger powers it, and it joins the home Wi-Fi. Anyone on
that Wi-Fi watches with a phone or laptop browser. Nothing goes through the
cloud. The car parks in the bay. The existing opener lifts the door and is
not touched by Baywatch today. LIFX bulbs on the same Wi-Fi
can be switched by the camera ({doc}`lights`).

```{figure} model/svg/garage-setup.svg
:alt: Interconnection view of TypicalGarage
:target: _images/garage-setup.svg

`TypicalGarage`: the camera sees the bay through its lens port. It takes
power from a USB charger and reaches the phone through the Wi-Fi router.
```

## Inside the M5Cam

```{figure} model/svg/m5cam.svg
:alt: Interconnection view of the M5Cam hardware
:target: _images/m5cam.svg

`M5Cam`: the ESP32 drives the OV2640 over the camera bus (DVP + SCCB) and
the status LED on GPIO 14. The unit's lens, USB, antenna and Grove ports are
bound (`=`) to the parts inside. See {doc}`hardware`.
```

## Firmware

```{figure} model/svg/firmware.svg
:alt: Interconnection view of the firmware parts
:target: _images/firmware.svg

`Firmware`: one frame buffer, shared under a camera lock, feeds the motion
task, the page server (port 80) and the stream server (port 81). See
{doc}`architecture`.
```

## Motion detector

```{figure} model/svg/motion-states.svg
:alt: State machine of the motion detector
:target: _images/motion-states.svg

`MotionDetector`: after a 6 s warm-up, one changed frame makes it
*suspect*, and a second in a row raises *movement*. A still scene goes
back to *calm*. Flipping the image starts the warm-up again. See
{doc}`motion`.
```

```{figure} model/svg/check-frame.svg
:alt: Action flow for one frame
:target: _images/check-frame.svg

`CheckFrame`: what the motion task does for every frame.
```

## Requirements

```{figure} model/svg/requirements.svg
:alt: Requirement tree
:target: _images/requirements.svg

The requirements and their definitions. The `satisfy` links to parts are in
the model source below.
```

## Baywatch Desk

A second ESP32 near the desk holds the only Bluetooth LE connection to a
Linak desk and shares it with the phones on the Wi-Fi ({doc}`desk`).

```{figure} model/svg/desk-hub.svg
:alt: Interconnection view of HomeOffice
:target: _images/desk-hub.svg

The hub between the desk (BLE) and the home Wi-Fi.
```

Inside its firmware, the page and Matter only post to the mailbox; one task
owns the BLE connection.

```{figure} model/svg/desk-firmware.svg
:alt: Interconnection view of DeskFirmware
:target: _images/desk-firmware.svg

Desk firmware parts.
```

```{figure} model/svg/desk-move.svg
:alt: State view of DeskMove
:target: _images/desk-move.svg

One move: every way it ends. Nothing resumes a move after the link is lost.
```

## Planned: door control

```{figure} model/svg/door-control.svg
:alt: Interconnection view of the planned door control
:target: _images/door-control.svg

`GarageWithDoorControl` (planned, not built). It specialises
`TypicalGarage` (`:>`) and adds a separate ESP32-C6 board. A reed switch on
the door tells the board whether the door is shut. A relay across the
opener's wall-button contacts lets the board "press" the button. The board
joins the same Wi-Fi to offer the door to Apple Home. See
{doc}`research/matter-homekit-garage`.
```

## Rendering the diagrams

The SVGs are committed in `docs/model/svg/`, so `just docs` works without
Java. CI renders them again from the model before every docs build. The
Pages build does too. A model that does not parse therefore fails the
pull request, and the published site always shows the current model.

```bash
just model   # check the model and redraw docs/model/svg/*.svg
just docs    # then build the site
```

`just model` runs `docs/model/render.py`. It needs **Java 21+** and
**Graphviz** (`dot`). On first use it downloads the pinned
[SysML v2 Pilot Implementation](https://github.com/Systems-Modeling/SysML-v2-Pilot-Implementation)
Jupyter kernel (release 2026-10, EPL-2.0) into `build-model/` and checks its
SHA-256. It then loads the model into the kernel without a notebook UI, so
the kernel checks it against the standard SysML v2 libraries, and draws
each view with `%viz`. Each run writes new element IDs into the SVGs, so
re-rendering an unchanged model still changes the files.

To edit the model with live checking, use a SysML v2 editor. For VS Code,
options include Sensmetry's
[SysIDE](https://github.com/sensmetry/sysml-2ls) (language server), the
[Astah SysML v2 Editor](https://astah.net/products/sysml-v2-editor-for-visual-studio-code/)
and the community
[SysML extension](https://github.com/daltskin/VSCode_SysML_Extension).
None of these has been tried on this model yet. The pilot kernel used by
`just model` is the reference that CI enforces.

## Model source

```{literalinclude} model/baywatch.sysml
:language: text
```
