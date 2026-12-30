# 🚧 Baywatch

**A garage bay camera.** Baywatch is ESP-IDF firmware for the M5Stack M5Cam
(ESP32 + OV2640) that streams the garage bay over Wi-Fi and raises an alarm
when something moves. "Bay" as in *garage bay*: no lifeguards involved.

These docs explain **what** the project does, **how** it works, and **why**
each technical decision was made, with the measurements behind them. They are
written for people and for LLMs picking up the project; see
[`llms.txt`](https://anandautam1.github.io/baywatch/llms.txt) for a
machine-oriented index.

```{toctree}
:maxdepth: 2
:caption: Project

overview
getting-started
hardware
architecture
resources
system-model
motion
lights
desk
web-api
configuration
software-factory
roadmap
```

```{toctree}
:maxdepth: 2
:caption: Decisions

decisions/index
```

```{toctree}
:maxdepth: 2
:caption: Studies

research/resolution
research/matter-homekit-garage
research/ota-over-wifi
research/desk-ui
```

```{toctree}
:maxdepth: 1
:caption: Working on the project

contributing-docs
```
