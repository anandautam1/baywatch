/*
 * Baywatch system model (SysML v2 textual notation).
 *
 * Source of truth for the diagrams in docs/system-model.md. Rendered by
 * docs/model/render.py with the SysML v2 Pilot Implementation kernel.
 * "Bay" means garage bay.
 */
package Baywatch {
    private import ScalarValues::*;

    doc /* A garage bay camera: an M5Stack M5Cam on the garage wall streams the
         * bay over Wi-Fi and raises an alarm when something moves. */

    /* ------------------------------------------------------------ ports */
    package Ports {
        doc /* What flows between the parts of the system. */

        port def UsbPowerPort { in item power; }
        port def WiFiPort { inout item packets; }
        port def CameraBusPort {
            doc /* DVP data D0-D7, VSYNC, HREF, PCLK, XCLK, plus SCCB (I2C) control. */
            in item pixels;
            out item control;
        }
        port def GpioPort { out item level; }
        port def GrovePort {
            doc /* HY2.0-4P: 5V, GND, IO13 and IO4 or IO12 depending on revision. */
            inout item signals;
        }
        port def LightPort { in item scene; }
        port def ButtonPort { in item press; }
        port def MagnetPort { in item doorClosed; }
        port def BleLinkPort {
            doc /* Bluetooth LE GATT link: commands out, height notifications in. */
            inout item gatt;
        }
    }

    /* ------------------------------------------------- hardware parts */
    package Hardware {
        private import Ports::*;

        part def ESP32 {
            doc /* ESP32-D0WDQ6 rev 1.0, dual core 240 MHz, 520 KB SRAM, Wi-Fi. */
            attribute flashMB : Integer = 4;
            attribute psram : Boolean = false;
            port cameraBus : ~CameraBusPort;
            port wifi : WiFiPort;
            port gpio14 : GpioPort;
            port grove : GrovePort;
        }

        part def OV2640 {
            doc /* 2 MP image sensor, JPEG output, fixed-focus lens (no autofocus). */
            port optics : LightPort;
            port bus : CameraBusPort;
        }

        part def StatusLED {
            doc /* On GPIO 14 per M5Stack docs; blinks while movement is seen. */
            port drive : ~GpioPort;
        }

        part def UsbUart {
            doc /* USB to serial bridge: power, flashing and the serial log. */
            port usb : UsbPowerPort;
        }

        part def M5Cam {
            doc /* The camera unit on the garage wall. */
            part mcu : ESP32;
            part sensor : OV2640;
            part led : StatusLED;
            part usbUart : UsbUart;

            port lens : LightPort;
            port usb : UsbPowerPort;
            port antenna : WiFiPort;
            port grove : GrovePort;

            bind lens = sensor.optics;
            bind usb = usbUart.usb;
            bind antenna = mcu.wifi;
            bind grove = mcu.grove;
            connect mcu.cameraBus to sensor.bus;
            connect mcu.gpio14 to led.drive;
        }

        part def UsbCharger { port out5V : ~UsbPowerPort; }
        part def WiFiRouter { port lan : ~WiFiPort; port phones : ~WiFiPort; }
        part def Phone { doc /* iPhone or laptop with a browser. */ port wifi : WiFiPort; }
        part def LinakDesk {
            doc /* Linak DPG standing desk (e.g. IKEA IDASEN). Motors and its own
                 * collision detection; accepts one BLE connection. */
            port ble : ~BleLinkPort;
        }
        part def DeskHub {
            doc /* Baywatch Desk: a classic ESP32 near the desk (apps/desk). */
            part mcu : ESP32;
            port ble : BleLinkPort;
            port antenna : WiFiPort;
            port usb : UsbPowerPort;
            bind antenna = mcu.wifi;
        }
        part def LifxBulb {
            doc /* LIFX smart bulb; LAN protocol on UDP 56700, no cloud. */
            port wifi : WiFiPort;
        }
    }

    /* --------------------------------------------- the garage (setup) */
    package Garage {
        private import Ports::*;
        private import Hardware::*;

        part def Bay {
            doc /* The parking space watched by the camera. */
            port aperture : ~LightPort;
        }
        part def Car;
        part def GarageDoor { port magnet : ~MagnetPort; }
        part def DoorOpener {
            doc /* Existing opener; its wall button can be bridged by a relay. */
            port wallButton : ButtonPort;
        }

        part def TypicalGarage {
            doc /* Typical installation: camera high on the back wall looking at
                 * the bay and the door, powered by a USB charger, on home Wi-Fi. */
            part bay : Bay;
            part car : Car;
            part door : GarageDoor;
            part opener : DoorOpener;
            part camera : M5Cam;
            part charger : UsbCharger;
            part router : WiFiRouter;
            part phone : Phone;
            part lights : LifxBulb[1..*];

            connect bay.aperture to camera.lens;
            connect charger.out5V to camera.usb;
            connect camera.antenna to router.lan;
            connect phone.wifi to router.phones;
            connect lights.wifi to router.phones;  // the camera switches them over Wi-Fi
            connect car to bay;      // parks in the bay
            connect opener to door;  // lifts the door
        }

        part garage : TypicalGarage;
    }

    /* ------------------------------------------------------ software */
    package Software {
        doc /* Firmware on the ESP32 (ESP-IDF). One frame buffer shared under a mutex. */

        part def CameraDriver { doc /* esp32-camera; pin map detected at boot. */ }
        part def FrameBuffer { doc /* One JPEG buffer, width x height / 5 bytes (61 KB at VGA). */ }
        part def MotionTask { doc /* Every ~300 ms: decode 1/8, box-average, compare to background. */ }
        part def LedTask { doc /* Wakes on the first frame over the threshold; blinks for 2 s. */ }
        part def LightsTask { doc /* One UDP socket: LIFX discovery, polling, control, movement routine. */ }
        part def PageServer { doc /* Port 80: /, /status, /capture.jpg, /orientation, /lights. */ }
        part def StreamServer { doc /* Port 81: /stream (MJPEG). */ }
        part def WiFiManager { doc /* Home network from sdkconfig.local, else own access point; mDNS. */ }
        part def Nvs { doc /* Saved settings: vflip, hmirror, lights routine. */ }

        part def Firmware {
            part driver : CameraDriver;
            part buffer : FrameBuffer;
            part detector : MotionTask;
            part led : LedTask;
            part lights : LightsTask;
            part web : PageServer;
            part streamer : StreamServer;
            part net : WiFiManager;
            part settings : Nvs;

            connect driver to buffer;
            connect buffer to detector;
            connect buffer to streamer;
            connect buffer to web;
            connect detector to led;
            connect detector to web;
            connect web to settings;
            connect web to net;
            connect streamer to net;
            connect detector to lights;
            connect web to lights;
            connect lights to settings;
            connect lights to net;
        }

        /* Motion detection behaviour */
        attribute def FrameChecked;
        attribute def WarmupElapsed;
        attribute def ChangeSeen;
        attribute def SceneStill;
        attribute def ImageFlipped;

        state def MotionDetector {
            doc /* Warm-up 6 s, motion when >= 3 % of the thumbnail changed on
                 * 2 frames in a row; a flip makes it re-learn. */
            entry; then warmingUp;

            state warmingUp { doc /* Copy every frame into the background. */ }
            accept WarmupElapsed then calm;

            state calm { doc /* Background adapts 1/8 per frame. */ }
            accept ChangeSeen then suspect;
            accept ImageFlipped then warmingUp;

            state suspect { doc /* One frame changed: LED blinks now; the event needs a second. */ }
            accept ChangeSeen then movement;
            accept SceneStill then calm;

            state movement { doc /* Alarm on the page, LED blinking, event logged. */ }
            accept SceneStill then calm;
        }

        action def CheckFrame {
            doc /* What the motion task does for one frame. */
            action grab { doc /* Take the camera lock and a JPEG frame. */ }
            then action decode { doc /* jpg2rgb565 at 1/8 scale (little-endian RGB565). */ }
            then action toGray { doc /* Box-average to at most 80x60, BT.601 luma. */ }
            then action compensate { doc /* Subtract the median difference (lights, exposure). */ }
            then action count { doc /* Pixels changed by more than 25 levels. */ }
            then action report { doc /* Update state, event log, LED. */ }
        }
    }


    /* ------------------------------------------------ Baywatch Desk */
    package Desk {
        doc /* A separate firmware on a second ESP32 that holds the only BLE
             * connection to a Linak desk and shares it over Wi-Fi (decision 0018). */
        private import Ports::*;
        private import Hardware::*;

        part def HomeOffice {
            doc /* The desk, the hub within BLE range, and phones on the home Wi-Fi. */
            part desk : LinakDesk;
            part hub : DeskHub;
            part charger : UsbCharger;
            part router : WiFiRouter;
            part phones : Phone[1..*];

            connect hub.ble to desk.ble;
            connect charger.out5V to hub.usb;
            connect hub.antenna to router.lan;
            connect phones.wifi to router.phones;
        }
        part office : HomeOffice;

        part def DeskTask { doc /* Owns the BLE connection; runs the move safety (components/linak). */ }
        part def NimbleHost { doc /* NimBLE central: scan, connect, bond, GATT. */ }
        part def Mailbox { doc /* Stop has priority; a new target replaces the old one. */ }
        part def DeskPage { doc /* Port 80: page, /status, JSON POST actions, no CORS. */ }
        part def MatterNode { doc /* Optional: Window Covering (lift) over Wi-Fi. */ }
        part def Oled { doc /* Optional SSD1306: height in cm, arrow, NO DESK. */ }
        part def DeskWiFi { doc /* sdkconfig.local network, else BAYWATCH-DESK-XXXX; baywatch-desk.local. */ }
        part def DeskNvs { doc /* Chosen desk, presets, calibration, bonds. Never a move. */ }

        part def DeskFirmware {
            part task : DeskTask;
            part ble : NimbleHost;
            part mailbox : Mailbox;
            part web : DeskPage;
            part matter : MatterNode[0..1];
            part oled : Oled[0..1];
            part net : DeskWiFi;
            part settings : DeskNvs;

            connect task to ble;
            connect web to mailbox;
            connect matter to mailbox;
            connect mailbox to task;
            connect task to oled;
            connect task to settings;
            connect web to net;
            connect matter to net;
        }

        attribute def MoveRequested;
        attribute def TargetReached;
        attribute def Stalled;
        attribute def WrongWay;
        attribute def NoNotification;
        attribute def MoveTimeout;
        attribute def StopPressed;
        attribute def LinkLost;

        state def DeskMove {
            doc /* One move. Never entered at boot, on reconnect or from a stored
                 * value; nothing resumes a move after LinkLost. */
            entry; then idle;

            state idle { doc /* Height reports only (also when the desk's own buttons are used). */ }
            accept MoveRequested then moving;

            state moving { doc /* Wake, stop, target; target again every 300 ms. */ }
            accept MoveRequested then moving;
            accept TargetReached then idle;
            accept Stalled then idle;
            accept WrongWay then idle;
            accept NoNotification then idle;
            accept MoveTimeout then idle;
            accept StopPressed then idle;
            accept LinkLost then idle;
        }
    }

    /* ---------------------------------------------------- requirements */
    package Requirements {
        private import Garage::*;
        private import Desk::*;

        requirement def LiveView {
            doc /* The bay shall be viewable live in a browser on the local network. */
            attribute minFps : Real = 5.0;
        }
        requirement def MovementAlarm {
            doc /* Movement in the bay shall raise an alarm on the page and the LED,
                 * without alarms for light changes or a still scene. */
        }
        requirement def NoCloud {
            doc /* No account, cloud service or app shall be needed. */
        }
        requirement def NoSecretsInRepo {
            doc /* Wi-Fi credentials shall never be committed (sdkconfig.local only). */
        }
        requirement def WorksOutOfTheBox {
            doc /* Without configuration the camera shall offer its own access point. */
        }

        requirement def DeskMoveSafety {
            doc /* Desk targets shall be clamped to configured limits, and a move
                 * shall stop when reached, stalled, moving the wrong way, silent
                 * for 1 s or too long; a lost link shall abandon it for good. */
        }
        requirement def NoCrossSiteMoves {
            doc /* Nothing that moves the desk shall be reachable by a GET or a
                 * cross-site request (JSON POST only, no CORS). */
        }

        requirement liveView : LiveView;
        requirement deskSafety : DeskMoveSafety;
        requirement noCrossSite : NoCrossSiteMoves;
        requirement movementAlarm : MovementAlarm;
        requirement noCloud : NoCloud;
        requirement noSecrets : NoSecretsInRepo;
        requirement outOfTheBox : WorksOutOfTheBox;

        satisfy liveView by garage.camera;
        satisfy movementAlarm by garage.camera;
        satisfy noCloud by garage.camera;
        satisfy outOfTheBox by garage.camera;
        satisfy deskSafety by office.hub;
        satisfy noCrossSite by office.hub;
        satisfy noCloud by office.hub;
    }

    /* ------------------------------------------- planned: door control */
    package PlannedDoorControl {
        doc /* Not built yet: see decision 0013. A separate ESP32-C6 board opens the
             * door through a relay and reads a reed switch; Apple Home via HomeKit
             * (and/or Matter). */
        private import Ports::*;
        private import Hardware::*;
        private import Garage::*;

        part def Relay {
            doc /* M5Stack Unit Relay: SPDT, 3 A, driven by one GPIO over Grove. */
            port coil : ~GpioPort;
            port contacts : ~ButtonPort;
        }
        part def ReedSwitch {
            doc /* Closes when the door magnet is near: door shut. */
            port sense : MagnetPort;
            port wire : GpioPort;
        }
        part def DoorBoard {
            doc /* ESP32-C6 running the HomeKit / Matter accessory. */
            port relayOut : GpioPort;
            port reedIn : ~GpioPort;
            port wifi : WiFiPort;
        }

        part def GarageWithDoorControl :> TypicalGarage {
            part doorBoard : DoorBoard;
            part relay : Relay;
            part reed : ReedSwitch;

            connect doorBoard.relayOut to relay.coil;
            connect relay.contacts to opener.wallButton;
            connect door.magnet to reed.sense;
            connect reed.wire to doorBoard.reedIn;
            connect doorBoard.wifi to router.lan;
        }
    }
}
