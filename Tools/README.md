# Tools
Various scripts / tools made to help develop BlueStar's software, these can be split into 3 catagories:

## Cameras
### [add-exif-data.sh](./add-exif-data.sh/) 
Every commerical camera solution will add on extra metadata about the camera sensor taking the photo, but because the camera system in BlueStar is (somewhat) custom, we have to add it ourselves. This was the step that showed that adding metadata to the photos really improved the results from WebODM for photogramatry.

### [cv2_fisheye_calibration.py](./cv2_fisheye_calibration.py`)
The cameras used in BlueStar are naturally fisheye from the lens, in addition to that, the flat view port present on them exaggerates the effects on the camera view. This script tries to calibrate around that, but it doesn't work well.

## Photogramatry
### [upload-to-webodm.py](./upload-to-webodm.py)
Before we switched to RealityKit, (WebODM)["https://github.com/WebODM/WebODM"] was used to generate the models of the coral garden, this script acted as a little helper so that i didn't need to build WebODM API functionality into the science officer GUI, which later worked out in my favour when we switched to Apple's RealityKit. -PC

### [webodm_bruteforce.py](./webodm_bruteforce.py)
During testing of WebODM, i was trying to figure out what the minimum settings I could get away with while maintaining the quality in an attempt to lower the overall time. I don't think I actually learned anything about what improved it because all of the results were various types of awful, although some looked really funky. -PC

### [realitykit_batch_tester.sh](./realitykit_batch_tester.sh)
Reverse idea of the WebODM bruteforce script, this used a bunch of different data sets to test the reliability instead of a single dataset for testing the reliabiltiy of various settings.

## Misc
### [image_to_array.py](./image_to_array.py)
Used to add the science officer themed nosignal image to the science officer gui.