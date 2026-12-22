#pragma once

// ============================================================
// BMI270.h — QMI8658 兼容层（自包含 I2C 驱动）
// 微雪 ESP32-S3-Touch-AMOLED-1.75C 板载 IMU 是 QMI8658 (I2C 0x6A)，
// 并非 stopwatch 板的 BMI270 (0x68/0x69)。
// 本文件用 Wire 直接驱动 QMI8658，实现 BMI270 的最小接口
// （beginI2C / getSensorData / .data.accelX...），使 LeanAngleMeter.h
// 的 G 值姿态仪算法无需改动即可在 175C 上运行。
// 不依赖 SensorLib 的任何 IMU 类，避免与新版 SensorQMI8658 命名冲突。
// ============================================================

#include <Arduino.h>
#include <Wire.h>

// BMI270 库常量兼容定义（LeanAngleMeter.h 用到）
#define BMI2_OK                0
#define BMI2_I2C_PRIM_ADDR     0x68
#define BMI2_I2C_SEC_ADDR      0x69

// QMI8658 寄存器
#define QMI_REG_WHO_AM_I       0x00
#define QMI_REG_CTRL1          0x02
#define QMI_REG_CTRL2          0x03   // 加速度: range[6:4] | odr[3:0]
#define QMI_REG_CTRL3          0x04   // 陀螺:   range[6:4] | odr[3:0]
#define QMI_REG_CTRL7          0x08   // bit0=accel en, bit1=gyro en
#define QMI_REG_AX_L           0x35   // 加速度 X/Y/Z 各 16bit, 小端
#define QMI_REG_GX_L           0x3B   // 陀螺   X/Y/Z 各 16bit, 小端

#define QMI_WHO_AM_I_VALUE     0x05

// 与 BMI270 库一致的传感器数据结构（字段名保持兼容，单位 g / dps）
typedef struct {
  float accelX;
  float accelY;
  float accelZ;
  float gyroX;
  float gyroY;
  float gyroZ;
} BMI270SensorData;

// BMI270 兼容类：内部直接驱动 QMI8658
class BMI270 {
 public:
  BMI270SensorData data;

  // 兼容 BMI270 的 beginI2C 调用；参数 addr 忽略（QMI8658 固定 0x6A）
  int beginI2C(uint8_t addr, TwoWire &wire = Wire) {
    (void)addr;
    _wire = &wire;
    _addr = 0x6A;  // 175C: QMI8658 高位地址

    // 读取 WHO_AM_I 校验芯片
    uint8_t who = readReg(QMI_REG_WHO_AM_I);
    if (who != QMI_WHO_AM_I_VALUE) {
      // 尝试备用地址 0x6B
      _addr = 0x6B;
      who = readReg(QMI_REG_WHO_AM_I);
      if (who != QMI_WHO_AM_I_VALUE) {
        Serial.printf("[IMU] QMI8658 not found (who=0x%02X)\n", who);
        return -1;  // 非 BMI2_OK
      }
    }

    // 软件复位 + 等待
    writeReg(QMI_REG_CTRL1, 0x01);   // bit0 = soft reset
    delay(15);
    writeReg(QMI_REG_CTRL1, 0x40);   // 传感器使能, 地址自动增量

    // 加速度 ±8G (range=0x02), ODR 112.1Hz (0x06)
    writeReg(QMI_REG_CTRL2, (0x02 << 4) | 0x06);
    // 陀螺 ±512DPS (range=0x05), ODR 112.1Hz (0x06)
    writeReg(QMI_REG_CTRL3, (0x05 << 4) | 0x06);
    delay(5);

    // 使能加速度计(bit0) + 陀螺仪(bit1)
    writeReg(QMI_REG_CTRL7, 0x03);
    delay(20);

    memset(&data, 0, sizeof(data));
    Serial.printf("[IMU] QMI8658 initialized (addr=0x%02X)\n", _addr);
    return BMI2_OK;
  }

  // 兼容 BMI270 的 getSensorData()：读取加速度(g)与角速度(dps)
  void getSensorData() {
    if (!_wire) return;
    uint8_t buf[6];

    // 加速度: 8G -> 8/32768 g per LSB
    if (readRegs(QMI_REG_AX_L, buf, 6)) {
      int16_t ax = (int16_t)((buf[1] << 8) | buf[0]);
      int16_t ay = (int16_t)((buf[3] << 8) | buf[2]);
      int16_t az = (int16_t)((buf[5] << 8) | buf[4]);
      const float s = 8.0f / 32768.0f;
      data.accelX = ax * s;
      data.accelY = ay * s;
      data.accelZ = az * s;
    }

    // 陀螺: 512DPS -> 512/32768 dps per LSB
    if (readRegs(QMI_REG_GX_L, buf, 6)) {
      int16_t gx = (int16_t)((buf[1] << 8) | buf[0]);
      int16_t gy = (int16_t)((buf[3] << 8) | buf[2]);
      int16_t gz = (int16_t)((buf[5] << 8) | buf[4]);
      const float s = 512.0f / 32768.0f;
      data.gyroX = gx * s;
      data.gyroY = gy * s;
      data.gyroZ = gz * s;
    }
  }

 private:
  TwoWire *_wire = nullptr;
  uint8_t _addr = 0x6A;

  uint8_t readReg(uint8_t reg) {
    uint8_t val = 0;
    readRegs(reg, &val, 1);
    return val;
  }

  bool readRegs(uint8_t reg, uint8_t *buf, uint8_t len) {
    if (!_wire) return false;
    _wire->beginTransmission(_addr);
    _wire->write(reg);
    if (_wire->endTransmission(false) != 0) return false;
    if (_wire->requestFrom(_addr, len) != len) return false;
    for (uint8_t i = 0; i < len; i++) buf[i] = _wire->read();
    return true;
  }

  void writeReg(uint8_t reg, uint8_t val) {
    if (!_wire) return;
    _wire->beginTransmission(_addr);
    _wire->write(reg);
    _wire->write(val);
    _wire->endTransmission();
  }
};
