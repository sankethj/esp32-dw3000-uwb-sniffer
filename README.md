# ESP32 DW3000 UWB Sniffer

This project is an ESP32 DW3000 based Ultra-Wideband (UWB) sniffer.  
It listens to UWB frames over the air and prints raw received frames and timestamps (sniffer's end) over the serial interface.

This project is intended for **UWB research, debugging, and learning purposes only**.


## Hardware Used

  - Makerfabs ESP32 DW3000 Board - https://github.com/Makerfabs/Makerfabs-ESP32-UWB-DW3000


## How to Use

- Install the Makerfabs DW3000 library.
- Compile and upload the project firmware to the board.
- Set the Baudrate to 115200.


## Example Output (Serial Monitor)

```text
Frame Received
Timestamp: 10200045  Frame_Length: 12
C5 CC 44 45 43 41 57 41 56 45 FE C1
```
Note: Change UWB COnfigurations accordingly, until the projects' next version.

## To-Do
- Multiple Configurations Support
- Visualization of Recieved Data with or without STS key in Local Webserver.

## References
- br101/zephyr-dw3000-examples
- Seemolabs