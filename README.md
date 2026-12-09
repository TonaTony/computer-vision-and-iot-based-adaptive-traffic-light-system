# Computer vision and IoT-based adaptive traffic light system

An AI and IoT-driven adaptive traffic signal controller for improving traffic flow, reducing fuel wastage, and reducing emissions.

![Picture1](./docs/img_1.jpg)

![Picture2](./docs/img_2.jpg)

![Picture3](./docs/img_3.jpg)

![Picture5](./docs/img_5.png)

## Project Overview

Old traffic lights run on fixed timers: every lane gets the same green time whether it holds two cars or twenty. There is no sensing, no data trail, and officers often have to override the signal by hand at peak hours.

This system replaces that with a closed control loop. A camera watches the intersection, a YOLO model counts vehicles in each lane, and an algorithm computes green and buffer durations from those counts. The timings are sent to an ESP32 that drives the signal. If the ESP32 stops receiving fresh timings, it falls back to a standard fixed timer so the light never stalls. The same data is sent to a web dashboard for live monitoring, role-based access and reporting.

**Key features**
- Per-lane vehicle detection with YOLOv11n (custom-trained weights in best.pt)
- Adaptive phase and buffer timing based on live vehicle counts
- Fail-safe ESP32 fallback timer when no payload arrives
- Control path kept separate from the observation path so the signal never depends on the web server or database
- Web dashboard: live stream, real-time phase counter, settings view, reports, user management
- Role-based access (admin, monitor) and MySQL logging (traffic_db)

## Tech Stack & Architecture

**Technologies**
- **Python 3**, **Ultralytics YOLO (YOLOv11n)** and **OpenCV** for detection and timing (python_engine)
- **C++ / Arduino framework** on an **ESP32** for signal actuation
- **Node.js** and **Express.js** for the web engine
- **MySQL** for the traffic_logs and users tables
- **HTML, CSS and JavaScript** for the dashboard pages

**Architecture**

![Architecture](./docs/architecture.png)

The python_engine is the producer. It detects vehicles, computes timings and sends the result down two independent paths:
1. **Control path (USB-Serial):** straight to the ESP32, which drives the lights. This works even if the network or web server is down.
2. **Observation path (HTTP/JSON):** to web_engine, which logs each record to MySQL and serves the same payload to the dashboard pages.

## Project Structure

```
.
├── README.md
├── LICENSE.txt
├── .gitignore
├── docs/
├── esp32_dev_kitc_cpp_code_files/
│   ├── adaptive_timer_esp32_v1.cpp
│   ├── adaptive_timer_esp32_v2.cpp
│   └── fixed_timer_esp32.cpp 
├── notebooks/ 
│   ├── data.yaml
│   └── train_yolo11_*.ipynb
├── python_engine/   
│   ├── app.py 
│   ├── best.pt  
│   ├── requirements.txt
│   └── .env.example
└── web_engine/   
    ├── server.js
    ├── package.json
    ├── .env.example
    └── public/
        ├── index.html
        ├── stream.html
        ├── phases.html
        ├── reports.html
        ├── settings.html
        ├── users.html
        ├── images/
        └── shared_css/
```

## Prerequisites & Installation

**Requirements**
- Python 3.9+ and pip
- Node.js 18+ and npm
- MySQL 8+
- A camera (USB or RTSP/IP stream)
- An ESP32 dev board, Arduino IDE or PlatformIO, and a USB cable
- Git

**1. Clone the or downloadrepository**
```bash
git clone <repo-url>
cd <repo-folder>
```

**2. Set up the database**
```
Note: I am making some changes on the database, the SQL code for
re-creating the database or a database export will be uploaded soon.
```

**3. Install the Python engine**
```bash
cd python_engine
pip install -r requirements.txt
copy .env.example .env      (macOS/Linux: cp .env.example .env)
```
Edit python_engine/.env with your camera source and serial port.

**4. Install the web engine**
```bash
cd ../web_engine
npm install
copy .env.example .env       (macOS/Linux: cp .env.example .env)
```
Edit web_engine/.env with your MySQL credentials and server port.

**5. Flash the ESP32**
1. Open the firmware you want from esp32_dev_kitc_cpp_code_files/ in the Arduino IDE or PlatformIO.
2. Select your ESP32 board and COM port.
3. Upload. Use adaptive_timer_esp32_v2.cpp for adaptive control, or fixed_timer_esp32.cpp as the fixed-timer baseline.

## Running the Project
```
Note: I will be uploading a list of the electronic components
and their layout soon.
```

Start the web engine first so it is ready to receive payloads, then the Python engine.

**Terminal 1: web engine**
```bash
cd web_engine
node server.js
```
Open the dashboard at http://localhost:[PORT] (the port set in web_engine/.env).

**Terminal 2: Python engine** (with the ESP32 connected over USB)
```bash
cd python_engine
python app.py
```

The Python engine begins detecting vehicles, sends timings to the ESP32 and posts payloads to the web engine. Log in to the dashboard to view the live stream, phase counter, settings and reports.

To test the fail-safe unplug or stop the Python engine. The ESP32 should fall back to its standard timer.

## Model Training & Reproduction

The detection model is YOLOv11n, trained in Google Colab on a custom vehicle dataset. The final weights are saved as python_engine/best.pt.

- notebooks/data.yaml holds the dataset configuration (paths and class names) and my Roboflow dataset link.
- notebooks/train_yolo11_*.ipynb is the training notebook.

**Note:** the original Colab notebook was lost due to connection drop before I did an export. A rebuilt notebook will be uploaded soon, and the filename is marked accordingly. Until it is published, the weights in best.pt are the trained result.

**To retrain or inspect training**
1. Open notebooks/train_yolo11_*.ipynb in [Google Colab](https://colab.research.google.com/) (File > Upload notebook) and set the runtime to **GPU**.
2. Upload the dataset and data.yaml, and update the paths in data.yaml to match.
3. Install the library: pip install ultralytics
4. Train:
   ```python
   from ultralytics import YOLO

   model = YOLO("yolo11n.pt")
   model.train(data="data.yaml", epochs=100, imgsz=640)
   ```
5. Download runs/detect/train/weights/best.pt and replace python_engine/best.pt.

## License

See [LICENSE.txt](LICENSE.txt).
