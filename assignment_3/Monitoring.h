#ifndef MONITORING_H
#define MONITORING_H

#include "driver/pcnt.h"

const uint32_t FINAL_REPORT_AFTER_SECONDS = 2u;

const uint32_t BUDGET_A_CYCLES = 672000u;
const uint32_t BUDGET_B_CYCLES = 960000u;
const uint32_t BUDGET_AGG_CYCLES = 480000u;
const uint32_t BUDGET_C_CYCLES = 1680000u;
const uint32_t BUDGET_D_CYCLES = 960000u;
const uint32_t BUDGET_S_CYCLES = 600000u;

uint32_t WorkKernel(uint32_t budget_cycles, uint32_t seed);

class TimingMonitor {
public:
  void setPeriodicReportEverySeconds(uint32_t seconds);
  void setFinalReportAfterSeconds(uint32_t seconds);

  void synch();

  void notifySRelease();

  void beginTaskA(uint32_t id);
  void endTaskA();
  void beginTaskB(uint32_t id);
  void endTaskB();
  void beginTaskAGG(uint32_t id);
  void endTaskAGG();
  void beginTaskC(uint32_t id);
  void endTaskC();
  void beginTaskD(uint32_t id);
  void endTaskD();
  void beginTaskS(uint32_t id);
  void endTaskS();

  bool allDeadlinesMet() const;

  bool pollReports();

  void report() const;
  void printFinalReport() const;

private:
  struct TaskStats {
    uint32_t jobs = 0;
    uint32_t misses = 0;
    uint32_t id = 0;
    bool active = false;
    uint64_t start_us = 0;
    uint64_t release_us = 0;
    uint64_t max_exec_us = 0;
    int64_t worst_lateness_us = 0;
    uint64_t deadline_us = 0;
  };

  TaskStats a_{ 0, 0, 0, false, 0, 0, 0, 0, 10000 };
  TaskStats b_{ 0, 0, 0, false, 0, 0, 0, 0, 20000 };
  TaskStats agg_{ 0, 0, 0, false, 0, 0, 0, 0, 20000 };
  TaskStats c_{ 0, 0, 0, false, 0, 0, 0, 0, 50000 };
  TaskStats d_{ 0, 0, 0, false, 0, 0, 0, 0, 50000 };
  TaskStats s_{ 0, 0, 0, false, 0, 0, 0, 0, 30000 };

  uint64_t t0_ = 0;
  uint64_t periodic_report_every_us_ = 0;
  uint64_t final_report_after_us_ = 0;
  uint64_t next_periodic_report_us_ = 0;
  uint64_t final_report_deadline_us_ = 0;
  bool final_report_printed_ = false;

  static const uint32_t S_RELEASE_Q_MAX = 32;
  uint64_t s_release_us_[S_RELEASE_Q_MAX]{};
  uint32_t s_q_head_ = 0;
  uint32_t s_q_tail_ = 0;
  uint32_t s_q_count_ = 0;

  static void resetTask(TaskStats &t);
  static void beginTask(TaskStats &t, uint32_t id, uint64_t release_us);
  static void endTask(TaskStats &t);

  uint64_t popSRelease();

  static void reportOne(const char *name, const TaskStats &t);
};

#endif