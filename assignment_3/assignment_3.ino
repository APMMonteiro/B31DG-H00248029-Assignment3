#include "driver/pcnt.h"
#include "Helpers.h"
#include "Monitoring.h"
#include <semaphore.h>

#define HAVE_BUTTONS false
#define TOG_PINS_ON_TASK false
#define MONITOR_RTOS_PERIOD 5

#define PIN_SYNC 18
#define PIN_IN_A 34
#define PIN_IN_B 35
#define PIN_IN_S 23
#define PIN_IN_MODE 22

#ifdef TOG_PINS_ON_TASK
#define PIN_ACK_A 32
#define PIN_ACK_B 12
#define PIN_ACK_AGG 14
#define PIN_ACK_S 25
#define PIN_ACK_C 26
#define PIN_ACK_D 27
#define DBG_WRITE(pin, val) digitalWrite(pin, val)
#else
#define DBG_WRITE(pin, val) \
  do { \
  } while (0)
#endif

#define PIN_ERR 12

// digikey uses this to make the code compatible with other IDEs though in the
// arduino ide it isnt a problem, regardless using app_cpu will make it so
// every task runs in the same core as per the spec
#if CONFIG_FREERTOS_UNICORE
static const BaseType_t app_cpu = 0;
#else
static const BaseType_t app_cpu = 1;
#endif

// in ms
#define TASK_A_PERIOD 10
#define TASK_B_PERIOD 20
#define TASK_AGG_PERIOD 20
#define TASK_S_PERIOD 30
#define TASK_C_PERIOD 50
#define TASK_D_PERIOD 50

TimingMonitor g_monitor;

#define PCNT_UNIT_A PCNT_UNIT_0
int16_t prev_count_A = 0;
#define PCNT_UNIT_B PCNT_UNIT_1
int16_t prev_count_B = 0;

uint32_t t_0 = 0;
bool started = false;

uint32_t last_release_A = 0;  // ms
uint32_t last_release_B = 0;
uint32_t last_release_AGG = 0;
uint32_t last_release_C = 0;
uint32_t last_release_D = 0;


// multi task variables
uint32_t last_token_A = 0;
uint32_t last_token_B = 0;
bool has_token_A = false;
bool has_token_B = false;
SemaphoreHandle_t mutex_AB;
int MAX_MUTEX_TICKS = 5;

// sync/mode stuff
volatile bool trig = false;
volatile bool mode = true;
void IRAM_ATTR sync_ISR() {
  trig = true;
}

void IRAM_ATTR mode_ISR() {
  mode = digitalRead(PIN_IN_MODE);
}

// sporadic stuff
volatile bool sporadic_flag = false;
uint32_t last_sporadic_release_time = 0;  // ms
uint32_t idxS = 0;
void IRAM_ATTR sporadic_ISR() {
  sporadic_flag = true;
}

int16_t get_counter(pcnt_unit_t unit, int16_t &prevValue) {
  int16_t now;
  pcnt_get_counter_value(unit, &now);

  int16_t delta = now - prevValue;
  prevValue = now;

  return delta;
}

void task_A() {
  static uint32_t idxA = 0;

  int16_t count_A = get_counter(PCNT_UNIT_0, prev_count_A);
  uint32_t seed = (idxA << 16) ^ count_A ^ 0xA1;

  g_monitor.beginTaskA(idxA);
  DBG_WRITE(PIN_ACK_A, HIGH);
  uint32_t token_A = WorkKernel(BUDGET_A_CYCLES, seed);
  DBG_WRITE(PIN_ACK_A, LOW);
  g_monitor.endTaskA();

  Serial.printf("A,%lu,%d,%lu\n", idxA, count_A, token_A);
  idxA++;

  xSemaphoreTake(mutex_AB, MAX_MUTEX_TICKS);
  last_token_A = token_A;
  has_token_A = true;
  xSemaphoreGive(mutex_AB);
}

void task_B() {
  static uint32_t idxB = 0;

  int16_t count_B = get_counter(PCNT_UNIT_1, prev_count_B);
  uint32_t seed = (idxB << 16) ^ count_B ^ 0xB2;

  g_monitor.beginTaskB(idxB);
  DBG_WRITE(PIN_ACK_B, HIGH);
  uint32_t token_B = WorkKernel(BUDGET_B_CYCLES, seed);
  DBG_WRITE(PIN_ACK_B, LOW);
  g_monitor.endTaskB();

  Serial.printf("B,%lu,%d,%lu\n", idxB, count_B, token_B);
  idxB++;

  xSemaphoreTake(mutex_AB, MAX_MUTEX_TICKS);
  last_token_B = token_B;
  has_token_B = true;
  xSemaphoreGive(mutex_AB);
}

void task_AGG() {
  static uint32_t idxAGG = 0;

  uint32_t agg;

  // this entire process could be done without using a mutex since we could
  // read each variable individually to variables local to the task (which
  // is okay since were using 32 bit ints on a 32 bit esp32 and we arent
  // worried about having an earlier or later version of the token)

  xSemaphoreTake(mutex_AB, MAX_MUTEX_TICKS);
  if (has_token_A && has_token_B) {
    agg = last_token_A ^ last_token_B;
  } else {
    agg = 0xDEADBEEF;
  }
  xSemaphoreGive(mutex_AB);


  uint32_t seed = (idxAGG << 16) ^ agg ^ 0xD4;

  g_monitor.beginTaskAGG(idxAGG);
  DBG_WRITE(PIN_ACK_AGG, HIGH);
  uint32_t token_AGG = WorkKernel(BUDGET_AGG_CYCLES, seed);
  DBG_WRITE(PIN_ACK_AGG, LOW);
  g_monitor.endTaskAGG();

  Serial.printf("AGG,%lu,%lu,%lu\n", idxAGG, agg, token_AGG);

  idxAGG++;
}

void task_S() {
  // if (!sporadic_flag) return;

  uint32_t now = millis();

  // if ((now - last_sporadic_release_time) < TASK_S_PERIOD) {
  //   sporadic_flag = false;  // ignore cuz using bouncing button to test
  //   return;
  // }

  // sporadic_flag = false;
  // last_sporadic_release_time = now;

  uint32_t seed = (idxS << 16) ^ 0x55;

  g_monitor.beginTaskS(idxS);
  DBG_WRITE(PIN_ACK_S, HIGH);
  uint32_t token_S = WorkKernel(BUDGET_S_CYCLES, seed);
  DBG_WRITE(PIN_ACK_S, LOW);
  g_monitor.endTaskS();

  Serial.printf("S,%lu,%lu\n", idxS, token_S);

  idxS++;
}

void task_C() {
  if (!mode) { return; }
  static uint32_t idxC = 0;

  uint32_t seed = (idxC << 16) ^ 0xC3;

  g_monitor.beginTaskC(idxC);
  DBG_WRITE(PIN_ACK_C, HIGH);
  uint32_t token_C = WorkKernel(BUDGET_C_CYCLES, seed);
  DBG_WRITE(PIN_ACK_C, LOW);
  g_monitor.endTaskC();

  Serial.printf("C,%lu,%lu\n", idxC, token_C);

  idxC++;
}

void task_D() {
  if (!mode) { return; }
  static uint32_t idxD = 0;

  uint32_t seed = (idxD << 16) ^ 0xD5;

  g_monitor.beginTaskD(idxD);
  DBG_WRITE(PIN_ACK_D, HIGH);
  uint32_t token_D = WorkKernel(BUDGET_D_CYCLES, seed);
  DBG_WRITE(PIN_ACK_D, LOW);
  g_monitor.endTaskD();

  Serial.printf("D,%lu,%lu\n", idxD, token_D);

  idxD++;
}

void task_A_RTOS(void *pvParameters) {
  TickType_t lastWakeTime = xTaskGetTickCount();
  const TickType_t freq = pdMS_TO_TICKS(TASK_A_PERIOD);

  while (true) {
    task_A();
    vTaskDelayUntil(&lastWakeTime, freq);
  }
}

void task_B_RTOS(void *pvParameters) {
  TickType_t lastWakeTime = xTaskGetTickCount();
  const TickType_t freq = pdMS_TO_TICKS(TASK_B_PERIOD);

  while (true) {
    task_B();
    vTaskDelayUntil(&lastWakeTime, freq);
  }
}

void task_AGG_RTOS(void *pvParameters) {
  TickType_t lastWakeTime = xTaskGetTickCount();
  const TickType_t freq = pdMS_TO_TICKS(TASK_AGG_PERIOD);

  while (true) {
    task_AGG();
    vTaskDelayUntil(&lastWakeTime, freq);
  }
}

void task_C_RTOS(void *pvParameters) {
  TickType_t lastWakeTime = xTaskGetTickCount();
  const TickType_t freq = pdMS_TO_TICKS(TASK_C_PERIOD);

  while (true) {
    task_C();
    vTaskDelayUntil(&lastWakeTime, freq);
  }
}

void task_D_RTOS(void *pvParameters) {
  TickType_t lastWakeTime = xTaskGetTickCount();
  const TickType_t freq = pdMS_TO_TICKS(TASK_D_PERIOD);

  while (true) {
    task_D();
    vTaskDelayUntil(&lastWakeTime, freq);
  }
}

void monitor_RTOS(void *pvParameters) {
  TickType_t lastWakeTime = xTaskGetTickCount();
  const TickType_t freq = pdMS_TO_TICKS(MONITOR_RTOS_PERIOD);

  while (true) {
    if (!g_monitor.allDeadlinesMet()) {
      digitalWrite(PIN_ERR, HIGH);
    }

    if (g_monitor.pollReports()) {
      vTaskSuspendAll();
      while (true) {
        asm volatile("nop");  // or exit
      }
    }

    vTaskDelayUntil(&lastWakeTime, freq);
  }
}

void task_S_RTOS(void *pvParameters) {
  last_sporadic_release_time = xTaskGetTickCount();

  while (true) {
    if (sporadic_flag) {
      TickType_t now = xTaskGetTickCount();
      if ((now - last_sporadic_release_time) >= pdMS_TO_TICKS(TASK_S_PERIOD)) {
        last_sporadic_release_time = now;
        sporadic_flag = false;

        task_S();
      }
    }

    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void setup() {
  Serial.begin(115200);
  g_monitor.setPeriodicReportEverySeconds(0);
  g_monitor.setFinalReportAfterSeconds(FINAL_REPORT_AFTER_SECONDS);

  // pinMode(PIN_IN_A, INPUT);
  // pinMode(PIN_IN_B, INPUT);
  pinMode(PIN_SYNC, INPUT_PULLUP);
  pinMode(PIN_IN_MODE, INPUT_PULLUP);
  // pinMode(PIN_SYNC, INPUT);
  if (HAVE_BUTTONS) {
    pinMode(PIN_IN_S, INPUT_PULLUP);
  } else {
    pinMode(PIN_IN_S, INPUT);
  }

  mutex_AB = xSemaphoreCreateMutex();

#if TOG_PINS_ON_TASK
  pinMode(PIN_ACK_A, OUTPUT);
  pinMode(PIN_ACK_B, OUTPUT);
  pinMode(PIN_ACK_AGG, OUTPUT);
  pinMode(PIN_ACK_S, OUTPUT);
  digitalWrite(PIN_ACK_A, LOW);
  digitalWrite(PIN_ACK_B, LOW);
  digitalWrite(PIN_ACK_AGG, LOW);
  digitalWrite(PIN_ACK_S, LOW);
#endif

  pinMode(PIN_ERR, OUTPUT);
  digitalWrite(PIN_ERR, LOW);

  for (int i = 0; i < 3; i++) {
    digitalWrite(PIN_ERR, HIGH);
    delay(100);
    digitalWrite(PIN_ERR, LOW);
    delay(100);
  }

  setupPCNT(PCNT_UNIT_A, PCNT_CHANNEL_0, PIN_IN_A);
  setupPCNT(PCNT_UNIT_B, PCNT_CHANNEL_1, PIN_IN_B);

  // TODO change to rising
  attachInterrupt(digitalPinToInterrupt(PIN_SYNC), sync_ISR, RISING);
  attachInterrupt(digitalPinToInterrupt(PIN_IN_S), sporadic_ISR, RISING);
  attachInterrupt(digitalPinToInterrupt(PIN_IN_MODE), mode_ISR, CHANGE);
  Serial.println("Waiting for SYNC...");
}

void loop() {
  if (!started) {
    if (trig) {
      pcnt_counter_clear(PCNT_UNIT_0);
      prev_count_A = 0;
      pcnt_counter_clear(PCNT_UNIT_1);
      prev_count_B = 0;

      xTaskCreatePinnedToCore(monitor_RTOS, "Monitor", 4096, NULL, 7, NULL, app_cpu);
      xTaskCreatePinnedToCore(task_A_RTOS, "TaskA", 4096, NULL, 6, NULL, app_cpu);
      xTaskCreatePinnedToCore(task_B_RTOS, "TaskB", 4096, NULL, 5, NULL, app_cpu);
      xTaskCreatePinnedToCore(task_AGG_RTOS, "TaskAGG", 4096, NULL, 5, NULL, app_cpu);
      xTaskCreatePinnedToCore(task_S_RTOS, "TaskS", 4096, NULL, 4, NULL, app_cpu);
      xTaskCreatePinnedToCore(task_C_RTOS, "TaskC", 4096, NULL, 3, NULL, app_cpu);
      xTaskCreatePinnedToCore(task_D_RTOS, "TaskD", 4096, NULL, 3, NULL, app_cpu);

      // took this out of the report but wanted to keep it somewhere
      // I should note that \texttt{xTaskCreatePinnedToCore()} specifies that the \texttt{ulStackDepth} parameter is given in bytes (\textit{``The size of the task stack specified as the NUMBER OF BYTES. Note that this differs from vanilla FreeRTOS.''}). However, measurements using \texttt{uxTaskGetStackHighWaterMark()} suggest that the paramter was still being taken to mean the number of 32 bit words.

      started = true;
      Serial.println("Started!");
      g_monitor.synch();
    }
    return;
  }
}
