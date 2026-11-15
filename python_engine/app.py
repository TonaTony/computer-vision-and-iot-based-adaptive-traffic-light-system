import cv2
import time
import json
import serial
import requests
import threading
import sys
import os
from dotenv import load_dotenv
from flask import Flask, Response
from waitress import serve
from ultralytics import YOLO

# Load the environment variables from the .env file
load_dotenv()

# CONFIGURATION
NODE_JS_API_URL = os.getenv("NODE_JS_API_URL")
ESP32_PORT = os.getenv("ESP32_PORT")
BAUD_RATE = int(os.getenv("BAUD_RATE"))
EVAL_INTERVAL = int(os.getenv("EVAL_INTERVAL"))

# Initialize Flask for MJPEG Stream
app = Flask(__name__)
output_frame = None
lock = threading.Lock()

if len(sys.argv) == 2 and sys.argv[1] == "1":
    source = int(os.getenv("USB_CAMERA_SOURCE"))
    camSource = 'USB Webcam'
elif len(sys.argv) == 2 and sys.argv[1] == "2":
    source = os.getenv("RTSP_CAMERA_SOURCE")
    camSource = 'RTSP Network Camera'
else:
    source = os.getenv("RTSP_CAMERA_SOURCE")
    camSource = 'RTSP Network Camera'


# Load Model
print("Loading YOLOv11 Custom Weights...")
model_info = 'YoloV11 Custom Model for Toy Car, detection_weight_size_18MB.'
libraries = 'ultralytics, opencv-python, pyserial, requests, flask...'
microController = "ESP32-DevKitC"

try:
    model = YOLO("best.pt")
except Exception as e:
    print(f"Model load failed: {e}. Ensure best.pt is in the directory.")
    sys.exit(1)

# Initialize Serial
try:
    esp32_serial = serial.Serial(ESP32_PORT, BAUD_RATE, timeout=1)
    time.sleep(2)
    print("HARDWARE: Connected to ESP32")
except Exception as e:
    print(f"HARDWARE: ESP32 not connected - {e}")
    esp32_serial = None

# CAMERA THREADING (Prevents Lag) 
class CameraStream:
    def __init__(self, src=0):
        self.stream = cv2.VideoCapture(src)

        # Set higher resolution (1920x1080)
        self.stream.set(cv2.CAP_PROP_FRAME_WIDTH, 1920)
        self.stream.set(cv2.CAP_PROP_FRAME_HEIGHT, 1080)

        self.ret, self.frame = self.stream.read()
        self.stopped = False
    
    def start(self):
        threading.Thread(target=self.update, args=(), daemon=True).start()
        return self
    
    def update(self):
        while not self.stopped:
            ret, frame = self.stream.read()
            if not ret:
                continue
            self.ret, self.frame = ret, frame
            
    def read(self):
        return self.frame
    
    def stop(self):
        self.stopped = True
        self.stream.release()

cam = CameraStream(source).start()

# FLASK STREAMING
def generate_mjpeg():
    global output_frame, lock
    while True:
        with lock:
            if output_frame is None:
                continue
            flag, encoded_img = cv2.imencode(".jpg", output_frame)
            if not flag:
                continue
        yield (b'--frame\r\n' b'Content-Type: image/jpeg\r\n\r\n' + bytearray(encoded_img) + b'\r\n')

@app.route("/video_feed")
def video_feed():
    return Response(generate_mjpeg(), mimetype="multipart/x-mixed-replace; boundary=frame")

def run_flask():
    #app.run(host="0.0.0.0", port=5000, debug=False, use_reloader=False)
    serve(app, host="0.0.0.0", port=5000)

threading.Thread(target=run_flask, daemon=True).start()

# MAIN INFERENCE LOOP 
print("Starting Main Edge Loop...")
last_dispatch = time.time()

try:
    while True:
        frame = cam.read()
        if frame is None:
            time.sleep(0.1)
            continue
            
        h, w = frame.shape[:2]
        
        # 1. DEFINE ASYMMETRIC COLUMN BOUNDARIES
        x1 = int(w * 0.47)  # Divider 1
        x2 = int(w * 0.54)  # Divider 2 (Center)
        x3 = int(w * 0.62)  # Divider 3
        
        col1_img = frame[0:h, 0:x1]
        col2_img = frame[0:h, x1:x2]
        col3_img = frame[0:h, x2:x3]
        col4_img = frame[0:h, x3:w]
        
        results = model(frame, classes=[0], verbose=False)[0]
        
        c_col1, c_col2, c_col3, c_col4 = 0, 0, 0, 0
        annotated_frame = results.plot()
        
        # Count based on bounding box center X positions
        for box in results.boxes.xywh:
            bx, by, bw, bh = int(box[0]), int(box[1]), int(box[2]), int(box[3])
            
            # Sort directly into the 4 columns
            if bx < x1: 
                c_col1 += 1
            elif bx >= x1 and bx < x2: 
                c_col2 += 1
            elif bx >= x2 and bx < x3: 
                c_col3 += 1
            else: 
                c_col4 += 1

        # Calculate phase totals (Outer lanes = Phase 1, Inner lanes = Phase 1)
        v_p1 = c_col2 + c_col3
        v_p2 = c_col1 + c_col4
        v_t = v_p1 + v_p2

        # DRAW COLUMN BOUNDARIES AND LABELS ON THE STREAM
        # 1. Draw 3 vertical line dividers instead of crosshairs (Blue lines, thickness 1)
        cv2.line(annotated_frame, (x1, 0), (x1, h), (255, 0, 0), 1)
        cv2.line(annotated_frame, (x2, 0), (x2, h), (255, 0, 0), 1)
        cv2.line(annotated_frame, (x3, 0), (x3, h), (255, 0, 0), 1)

        # 2. Overlay Labels & Counts distributed horizontally across the columns (Yellow text)
        font = cv2.FONT_HERSHEY_SIMPLEX
        cv2.putText(annotated_frame, f"C1: {c_col1}", (10, 30), font, 0.6, (0, 255, 255), 2)
        cv2.putText(annotated_frame, f"C2: {c_col2}", (x1 + 10, 30), font, 0.6, (0, 255, 255), 2)
        cv2.putText(annotated_frame, f"C3: {c_col3}", (x2 + 10, 30), font, 0.6, (0, 255, 255), 2)
        cv2.putText(annotated_frame, f"C4: {c_col4}", (x3 + 10, 30), font, 0.6, (0, 255, 255), 2)
        
        # 3. Keep the master summary at the bottom of the screen (Green text)
        cv2.putText(annotated_frame, f"Phase1(c1+c4): {v_p1} <<>> Phase2(c2+c3): {v_p2}", (10, h - 20), font, 0.6, (0, 255, 255), 2)

        # Update global frame for Flask Stream
        with lock:
            output_frame = annotated_frame.copy()

     
        # 3. CALCULATE AND DISPATCH (Every 10 seconds)
        if time.time() - last_dispatch >= EVAL_INTERVAL:
            # Calculate phase splits
            bf1 = 1000
            bf2 = 1000
            p1_ms = 1000
            p2_ms = 1000
            v_holder = 0

            if v_p1 == 0 and v_p2 == 0:
                bf1 = 6000
                bf2 = 5000
                p1_ms = 0
                p2_ms = 0
            if v_p1 == 0 and v_p2 > 0 and v_p2 < 4:
                bf1 = 0
                bf2 = 5000
                p1_ms = 0
                p2_ms = 6000               
            if v_p1 == 0 and v_p2 > 3:
                bf1 = 0
                bf2 = 5000
                v_holder = v_p2 * 2000
                p1_ms = 0
                p2_ms = min(v_holder, 55000)     
            if v_p1 > 0 and v_p1 < 4 and v_p2 == 0:
                bf1 = 5000
                bf2 = 0
                p1_ms = 6000
                p2_ms = 0
            if v_p1 > 0 and v_p1 > 3 and v_p2 == 0:
                bf1 = 5000
                bf2 = 0
                v_holder = v_p1 * 2000
                p1_ms = min(v_holder, 55000)
                p2_ms = 0
            if v_p1 > 0 and v_p2 > 0 and v_t < 26:
                bf1 = 5000
                bf2 = 5000
                p1_ms = v_p1 * 2000
                p2_ms = v_p2 * 2000
            if v_p1 > 0 and v_p2 > 0 and v_t > 25:
                v_p1_f = float(v_p1)
                v_p2_f = float(v_p2)
                v_t_f = float(v_t)
                
                p1_rat = v_p1_f / v_t_f
                p2_rat = v_p2_f / v_t_f

                p1_t_i = int(p1_rat * 50) 
                p2_t_i = int(p2_rat * 50)

                p_t_i = p1_t_i + p2_t_i
                vc_temp = 50 - p_t_i

                if vc_temp == 0:
                    pass
                elif vc_temp > 0 and p1_t_i > p2_t_i:
                    p1_t_i = p1_t_i + vc_temp
                elif vc_temp > 0 and p2_t_i > p1_t_i:
                    p2_t_i = p2_t_i + vc_temp
                elif vc_temp < 0 and p1_t_i > p2_t_i:
                    p2_t_i = p2_t_i + vc_temp
                elif vc_temp < 0 and p2_t_i > p1_t_i:
                    p1_t_i = p1_t_i + vc_temp
                bf1 = 5000
                bf2 = 5000
                p1_ms = p1_t_i * 1000
                p2_ms = p2_t_i * 1000                

            print('Phase1: ', p1_ms,' Buffer1: ', bf1, ' Phase2: ', p2_ms,' Buffer2: ', bf2)
            
            payload = { "mode": "adaptive", "p1": p1_ms, "p2": p2_ms, "cars_p1": v_p1, "cars_p2": v_p2, "buffer1": bf1, "buffer2": bf2}
            
            # Hardware Dispatch
            if esp32_serial:
                try:
                    esp32_serial.write((json.dumps(payload) + '\n').encode('utf-8'))
                except:
                    print('--------------------Serial payload delivery failed')
                    pass # Keep loop alive if USB drops
            
            # Web Server Dispatch
            # Adding System Config Info to Payload
            webPayload = {"mode": "adaptive", "p1": p1_ms, "p2": p2_ms, "cars_p1": v_p1, "cars_p2": v_p2, "buffer1": bf1, "buffer2": bf2,
                        "microcontoller": microController, "source": camSource, "ESP32_PORT": ESP32_PORT,
                        "model_info": model_info, "PAYLOAD_INTERVAL": EVAL_INTERVAL, "pyhton_libraries": libraries}
            try:
                requests.post(NODE_JS_API_URL, json=webPayload, timeout=2)
            except:
                print('----------------------------------------Web server payload delivery failed')
                pass
                
            last_dispatch = time.time()
except KeyboardInterrupt:
    print("Shutting down...")
finally:
    cam.stop()
    if esp32_serial: esp32_serial.close()