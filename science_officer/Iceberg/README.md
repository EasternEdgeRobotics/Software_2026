# Iceberg Mapping
## Required Packages
### pip
Generic:
```
pip install matplotlib tk opencv-python numpy
```

### uv
Sync the repo with uv.
```
uv sync
```

## Iceberg Mapper

## Iceberg Depth
### Keys:
| Key | Action                         |
|-----|--------------------------------|
| Q   | Quit                           |
| 2   | Capture Frame / Pause          |
| 3   | Reset Points                   |
| 4   | Toggle Fisheye Correction      |
| 5   | Toggle Vertical Pole refrence  |
| 6   | Enable Grid                    |

### Examples:
RTSP w/ ffmpeg backend
```
python3 Iceberg_Max_Depth.py --source-type video --capture-backend ffmpeg --resolution 1280x720 --source rtsp://192.168.137.200:8554/cam
```
USB w/ OpenCV backend
```
python3 Iceberg_Max_Depth.py --source-type usb --capture-backend opencv --resolution 1280x720 --source usb0
```
RTSP w/ ffmpeg backend and fisheye correction
```
python3 Iceberg_Max_Depth.py --source-type video --capture-backend ffmpeg --resolution 1280x720 --source rtsp://192.168.137.200:8554/cam --fisheye-correction --disable-vertical-pole --enable-grid
```
USB w/ OpenCV backend and fisheye correction
```
python3 Iceberg_Max_Depth.py --source-type usb --capture-backend opencv --resolution 1280x720 --source usb0 --fisheye-correction
```