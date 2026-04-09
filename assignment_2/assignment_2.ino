#include "driver/pcnt.h"
#include "Helpers.h"
#include "Monitoring.h"

#define HAVE_BUTTONS true

#define PIN_SYNC 18
#define PIN_IN_A 34
#define PIN_IN_B 35
#define PIN_IN_S 22

#define PIN_ACK_A 32
#define PIN_ACK_B 12
#define PIN_ACK_AGG 14
#define PIN_ACK_S 27
#define PIN_ERR 12

// in ms
#define TASK_A_PERIOD 10
#define TASK_B_PERIOD 20
#define TASK_AGG_PERIOD 20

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

uint32_t last_token_A = 0;
uint32_t last_token_B = 0;
bool has_token_A = false;
bool has_token_B = false;

// sync stuff
volatile bool trig = false;
void IRAM_ATTR sync_ISR() {
  trig = true;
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
  digitalWrite(PIN_ACK_A, HIGH);
  uint32_t token_A = WorkKernel(BUDGET_A_CYCLES, seed);
  digitalWrite(PIN_ACK_A, LOW);
  g_monitor.endTaskA();

  Serial.printf("A,%lu,%d,%lu\n", idxA, count_A, token_A);
  idxA++;

  last_token_A = token_A;
  has_token_A = true;
}

void task_B() {
  static uint32_t idxB = 0;

  int16_t count_B = get_counter(PCNT_UNIT_1, prev_count_B);
  uint32_t seed = (idxB << 16) ^ count_B ^ 0xB2;

  g_monitor.beginTaskB(idxB);
  digitalWrite(PIN_ACK_B, HIGH);
  uint32_t token_B = WorkKernel(BUDGET_B_CYCLES, seed);
  digitalWrite(PIN_ACK_B, LOW);
  g_monitor.endTaskB();

  Serial.printf("B,%lu,%d,%lu\n", idxB, count_B, token_B);
  idxB++;

  last_token_B = token_B;
  has_token_B = true;
}

void task_AGG() {
  static uint32_t idxAGG = 0;

  uint32_t agg;

  if (has_token_A && has_token_B) {
    agg = last_token_A ^ last_token_B;
  } else {
    agg = 0xDEADBEEF;
  }

  uint32_t seed = (idxAGG << 16) ^ agg ^ 0xD4;

  g_monitor.beginTaskAGG(idxAGG);
  digitalWrite(PIN_ACK_AGG, HIGH);
  uint32_t token_AGG = WorkKernel(BUDGET_AGG_CYCLES, seed);
  digitalWrite(PIN_ACK_AGG, LOW);
  g_monitor.endTaskAGG();

  Serial.printf("AGG,%lu,%lu,%lu\n", idxAGG, agg, token_AGG);

  idxAGG++;
}

void task_S() {
  if (!sporadic_flag) return;

  uint32_t now = millis();

  if ((now - last_sporadic_release_time) < 30) {
    sporadic_flag = false;  // ignore cuz using bouncing button to test
    return;
  }

  sporadic_flag = false;
  last_sporadic_release_time = now;

  uint32_t seed = (idxS << 16) ^ 0x55;

  g_monitor.beginTaskS(idxS);
  digitalWrite(PIN_ACK_S, HIGH);
  uint32_t token_S = WorkKernel(BUDGET_S_CYCLES, seed);
  digitalWrite(PIN_ACK_S, LOW);
  g_monitor.endTaskS();

  Serial.printf("S,%lu,%lu\n", idxS, token_S);

  idxS++;
}

void setup() {
  Serial.begin(115200);
  g_monitor.setPeriodicReportEverySeconds(0);
  g_monitor.setFinalReportAfterSeconds(FINAL_REPORT_AFTER_SECONDS);

  pinMode(PIN_IN_A, INPUT);
  pinMode(PIN_IN_B, INPUT);
  if (HAVE_BUTTONS) {
    pinMode(PIN_SYNC, INPUT_PULLUP);
    pinMode(PIN_IN_S, INPUT_PULLUP);
  } else {
    pinMode(PIN_SYNC, INPUT);
    pinMode(PIN_IN_S, INPUT);
  }

  pinMode(PIN_ACK_A, OUTPUT);
  pinMode(PIN_ACK_B, OUTPUT);
  pinMode(PIN_ACK_AGG, OUTPUT);
  pinMode(PIN_ACK_S, OUTPUT);
  pinMode(PIN_ERR, OUTPUT);
  digitalWrite(PIN_ACK_A, LOW);
  digitalWrite(PIN_ACK_B, LOW);
  digitalWrite(PIN_ACK_AGG, LOW);
  digitalWrite(PIN_ACK_S, LOW);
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
  Serial.println("Waiting for SYNC...");
}

void loop() {
  if (!started) {
    if (trig) {
      t_0 = millis();
      last_release_A = t_0 - TASK_A_PERIOD;
      last_release_B = t_0 - TASK_B_PERIOD;
      last_release_AGG = t_0 - TASK_AGG_PERIOD;

      pcnt_counter_clear(PCNT_UNIT_0);
      prev_count_A = 0;
      pcnt_counter_clear(PCNT_UNIT_1);
      prev_count_B = 0;

      started = true;
      Serial.println("Started!");
      g_monitor.synch();
    }
    return;
  }

  uint32_t now = millis();

  if ((now - last_release_A) >= TASK_A_PERIOD) {
    last_release_A += TASK_A_PERIOD;
    task_A();
  }

  if ((now - last_release_B) >= TASK_B_PERIOD) {
    last_release_B += TASK_B_PERIOD;
    task_B();
  }

  if ((now - last_release_AGG) >= TASK_AGG_PERIOD) {
    last_release_AGG += TASK_AGG_PERIOD;
    task_AGG();
  }

  task_S();

  if (!g_monitor.allDeadlinesMet()) {
    digitalWrite(PIN_ERR, HIGH); //todo
  }

  if (g_monitor.pollReports()) {
    int16_t count_A = get_counter(PCNT_UNIT_0, prev_count_A);  
    int16_t count_B = get_counter(PCNT_UNIT_1, prev_count_B);
    Serial.printf("Delta: A=%lu B=%lu\n", count_A, count_B);
    Serial.printf("Total: A=%lu B=%lu\n", prev_count_A, prev_count_B);
    while (true) {
      asm volatile("nop");  // or exit
    }
  }
}
