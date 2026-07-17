# Science OFficer
All python scripts should be ran from within the science_officer directory

## Science Officer GUI
A modified version of the main [BlueStar Frontend](/ros_workspace/src/bluestar_frontend/) to make it more useful for the Flume tank science officer tasks. 
Changes include:
- VET (Virtual Electrical Tape) uses a non opaque boarder.
- No dependancy on ROS meaning it can be run on macOS and Linux.
- Configs save onto the local filesystem, because it can't use ROS to store them on the ROV.
- More user-friendly keybinds for taking photos.
- Photogramatry upload functionality.


## Coral Garden
### Garden Scale
Modified version of the iceberg measurement script to allow manual measurement of the coral garden.

### webodm_upload.py
Pretty sure this is the same as [upload-to-webodm.py](/Tools/upload-to-webodm.py) but I can't think of why i would've kept both. -PC

### realitykit_scale
A simple cli program written in Swift to use Apple's Realitykit on macOS, also includes a python script to allow the science officer frontend to use realitykit with minimal changes.

## Iceburg Measurement
### Iceberg_Max_Depth.py
Meaures the legnth of icebergs using the 60cm known located at the top of the iceberg as a pixel scale reference.

### Iceberg_threat_calc.xlsx & Iceberg_threat_calc_with_clear.xlsm
2 excel sheets used to calculate the iceberg threat levels for Flume.

### iceberg_mapper.py
Made very last minute, because of a last minute readover of the MATE rules, this ended up being not used on deck because we were reassured it wasn't required in the Q&A.


## Invasive Crab Monitoring
### yolo_detect.py
Using YOLO, this detects invasive crabs using a custom model trained by Patrick, The Crab King.


## Shared
### frame_capture.py
A basic library built to standardize getting frames over RTSP, this was required because OpenCV's built in system for getting frames has insane amounts of latency on macOS and Windows.

### common_args.py
Because much of the code is shared between the various python scripts, they also need the same command line args.

### opencv_helpers.py
Various tiny functions to simplify certain shared tasks, such as text with a background or the zoom cursor.

### fisheye_list.py
Contains the fisheye calibration results for BlueStar's cameras.

## launch_task.sh
Simple shell script to open the various tools required for each Flume tank task.