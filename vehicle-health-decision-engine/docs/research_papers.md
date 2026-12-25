# Research papers for the vehicle health project

Grouped by the part of the project each one supports. ★ marks the papers to read first.

## 1. Road and vehicle sensing with accelerometers and GPS (the foundations)
- ★ Eriksson, Girod, Hull, Newton, Madden, Balakrishnan. **"The Pothole Patrol: Using a Mobile Sensor Network for Road Surface Monitoring."** ACM MobiSys 2008. Uses a 3-axis accelerometer and GPS on taxis, with simple machine learning to find road anomalies. It's the closest ancestor of this project's design. https://people.cs.rutgers.edu/~badri/553dir/papers/sensor/mobisys08.pdf
- ★ Mohan, Padmanabhan, Ramjee. **"Nericell: Rich Monitoring of Road and Traffic Conditions using Mobile Smartphones."** ACM SenSys 2008 (Test-of-Time Award 2019). Detects braking, bumps and potholes from an accelerometer, a technique called "triggered sensing". https://www.microsoft.com/en-us/research/project/nericell/
- Bhatt et al. **"Intelligent Pothole Detection and Road Condition Assessment."** arXiv:1710.02595 (CMU). Adds the gyroscope to accelerometer-based detection. https://arxiv.org/abs/1710.02595
- **Pothole detection with smartphone vibration sensors and GPS.** Sensors, 2020. https://pmc.ncbi.nlm.nih.gov/articles/PMC7583950

## 2. Crash and rollover detection
- ★ White, Thompson, Turner, Dougherty, Schmidt. **"WreckWatch: Automatic Traffic Accident Detection and Notification with Smartphones."** Mobile Networks and Applications 16 (2011), pp. 285–303. DOI 10.1007/s11036-011-0304-8. Covers an acceleration-threshold crash model and how to cut false positives. https://www.dre.vanderbilt.edu/~schmidt/PDF/wreckwatch.pdf
- **"IoT-Enabled Vehicle Accident Detection System Using ESP32 with GPS Tracking and Dual-Channel Emergency Alerts."** EAMCON 2025, Atlantis Press. Uses the same hardware as this project: ESP32, MPU6050 and NEO-6M. https://www.atlantis-press.com/proceedings/eamcon-25/126020771
- **"Real-Time Car Crash Detection and Notifier Using GPS Module and IoT."** MARI 6(2), 71–79 (UTHM, 2025). Uses an ESP32 + MPU6050 for orientation/rollover, with GPS accuracy tested in 4 environments. https://publisher.uthm.edu.my/periodicals/index.php/mari/article/view/19662

## 3. Driving behaviour (harsh braking, speeding, aggressive driving)
- ★ Johnson, Trivedi. **"Driving Style Recognition Using a Smartphone as a Sensor Platform" (MIROAD).** IEEE ITSC 2011, pp. 1609–1615. DOI 10.1109/ITSC.2011.6083078. Classifies driving with Dynamic Time Warping (DTW) on IMU data and detected 97% of aggressive events.
- Ferreira et al. **"Driver behavior profiling: An investigation with different smartphone sensors and machine learning."** PLOS ONE 2017. Compares sensors and classifiers. https://pmc.ncbi.nlm.nih.gov/articles/PMC5386255
- Gatteschi et al. **"Comparing Algorithms for Aggressive Driving Event Detection Based on Vehicle Motion Data."** IEEE Trans. Vehicular Technology, 2021. Compares 14 methods (thresholds, anomaly detection, ML). https://iris.polito.it/bitstream/11583/2933172/1/final_manuscript.pdf
- **"Evaluation of 1D and 2D Deep CNNs for Driving Event Recognition."** Sensors 2022. https://pmc.ncbi.nlm.nih.gov/articles/PMC9185469

## 4. Vibration-based fault diagnosis (vehicle health)
- ★ Siegel et al. (MIT). **Wheel imbalance detection from accelerometer vibration** (FFT + PCA + supervised ML). This matches the project's `wheel_weight` test label. https://dspace.mit.edu/handle/1721.1/117420
- Prażnowski et al. **Wheel imbalance classification from body vibration + speed with ML.** Sensors 2023. Accuracy falls at high speed, which is a useful limitation to cite. https://pmc.ncbi.nlm.nih.gov/articles/PMC9965739/
- **"Application of MEMS Accelerometers in Dynamic Vibration Monitoring of a Vehicle."** Micromachines 2023. Shows that cheap MEMS sensors like the MPU6050 are valid for this. https://www.ncbi.nlm.nih.gov/pmc/articles/PMC10223881/
- **Engine misfire detection with a MEMS accelerometer + EMD + DCNN-LSTM.** Vibrations in Physical Systems 36(1), 2025. https://vibsys.put.poznan.pl/_journal/2025-36-1/articles/vps_2025102.pdf

## 5. Predictive maintenance (the decision engine)
- ★ Theissler, Pérez-Velázquez, Kettelgerdes, Elger. **"Predictive maintenance enabled by machine learning: Use cases and challenges in the automotive industry."** Reliability Engineering & System Safety 215 (2021) 107864. DOI 10.1016/j.ress.2021.107864. Open access, and the best survey to frame the project.
- Arena et al. **"Predictive Maintenance in the Automotive Sector: A Literature Review."** Math. Comput. Appl. 27(1), 2022. DOI 10.3390/mca27010002

## 6. Algorithms used inside the pipeline
- ★ Liu, Ting, Zhou. **"Isolation Forest."** IEEE ICDM 2008, pp. 413–422. DOI 10.1109/ICDM.2008.17. Unsupervised anomaly detection that needs no fault labels.
- Madgwick, Harrison, Vaidyanathan. **"Estimation of IMU and MARG Orientation Using a Gradient Descent Algorithm."** IEEE ICORR 2011. Pitch and roll from MPU6050 data, for the tilt and rollover alert. Report version: https://courses.cs.washington.edu/courses/cse466/14au/labs/l4/madgwick_internal_report.pdf

## 7. Running ML on the ESP32 (TinyML, future work)
- Trilles, Hammad, Iskandaryan. **Systematic literature mapping of TinyML anomaly detection on microcontrollers** (18 papers, 2021–2023). Internet of Things, 2024. Check the exact title in the PDF. https://diposit.ub.edu/dspace/bitstream/2445/209549/1/1-s2.0-S2542660524000052-main.pdf
- Capogrosso et al. **"A Machine Learning-Oriented Survey on Tiny Machine Learning."** IEEE Access 2024. https://arxiv.org/abs/2309.11932
- **"TinyML: Tools, Applications, Challenges, and Future Research Directions."** arXiv:2303.13569. https://arxiv.org/abs/2303.13569
- Benmachiche, Rais, Slimi. **"Real-Time Machine Learning for Embedded Anomaly Detection."** arXiv:2512.19383 (2025). https://arxiv.org/abs/2512.19383

## The gap this project fills
Most prior work uses a **smartphone** (Nericell, WreckWatch, MIROAD), and the ESP32 papers use **fixed thresholds** for crash alerts only. This project combines a dedicated low-cost logger (ESP32 + MPU6050 + GPS + temperature, with SD logging from power-on) with a **decision engine** that judges vehicle health over time (baseline per vehicle, anomaly scoring, explanations), not just single crash events.
