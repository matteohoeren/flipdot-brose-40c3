#ifndef FLIPDOT_CLASSES_H
#define FLIPDOT_CLASSES_H

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "buffers/ws2812buffer.h"
extern WS2812Buffer* ledBuffer;
extern TaskHandle_t ledTask;

#endif //FLIPDOT_CLASSES_H
