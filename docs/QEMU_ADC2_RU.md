# Почему QEMU зависал до app_main

Повторено на исходном неизменённом ESP32-C3 образе 180183e44eef71e12d09a683a7f5ecee25b9220f,
[артефакт 16666134810](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49092066857/artifacts/16666134810).
Оригинальные байты и адреса сверены по SHA-256. Эмулятор Espressif 9.2.2
esp_develop_9.2.2_20260417, без сетевого адаптера.
Типовой QEMU eFuse-файл с ревизией C3 v0.3 приводил к остановке после
предупреждения калибровки. В трассе до app_main: PC 0x42023aac–0x42023ab8
циклически читает 0x60040044, ожидая бит 30 ADC2_DONE. Из исходников
[SDK ADC](https://github.com/espressif/esp-idf/blob/051e4c4eb20346e043cdd47bc388fde75ff8af63/components/esp_hw_support/adc_share_hw_ctrl.c#L69-L88)
и [регистра ADC2](https://github.com/espressif/esp-idf/blob/051e4c4eb20346e043cdd47bc388fde75ff8af63/components/soc/esp32c3/register/soc/apb_saradc_reg.h#L383-L395):
при отсутствии калибровочных данных запускается программная самокалибровка.
[Модель ESP32-C3 QEMU](https://github.com/espressif/qemu/blob/esp-develop-9.2.2-20260417/hw/riscv/esp32c3.c#L396-L426)
не реализует SAR ADC на этой шине; считываемый ноль не завершает этот цикл.

В тестовом файле изменился один байт: ревизия `blob[38]=0x0c` прежняя,
`blob[64]=1` синтетически задаёт BLK_VERSION_MAJOR. **Только QEMU**,
не настоящий eFuse, без изменения прошивки. Исходный образ дошёл до
`Calling app_main()`, `Lab resources`, `I2C ready` и корректного
`No valid measurement: 2` (внешний I²C/SHT40 модель не предоставляет).
Стартовый heap 266856 Б, минимум 266340 Б, крупнейший блок 131072 Б,
запас стека задачи измерения 2656 Б. Это старый образ без сетевых
нагрузок, а не измерения реальной платы или нового сетевого профиля.
