#include "app/validation.h"
#include <stdexcept>
#include <iostream>
using namespace mapper;
void check(bool x){if(!x)throw std::runtime_error("UI snapshot contract");}
int main(){try{
 app::ValidationObservation o;check(!o.ui_snapshot());
 input::UnifiedPhysicalInputFrame f;f.valid=true;f.timestamp_ns=100;f.sequence=1;f.buttons={false};f.axes={123};f.hats={0};
 o.accept_frame(42,f);o.unified(f);auto first=o.ui_snapshot();check(first&&first->instance==42&&first->axes[0]==123&&!first->buttons[0]);
 f.buttons[0]=true;f.sequence=2;f.timestamp_ns=200;o.unified(f);
 f.buttons[0]=false;f.sequence=3;f.timestamp_ns=300;o.unified(f);
 auto next=o.ui_snapshot();check(next&&next->presses[0]==1&&!next->buttons[0]&&next->sequence==3);
 f.buttons.assign(300,true);f.axes.assign(70,100);f.hats.assign(20,1);f.sequence=4;o.unified(f);
 auto bounded=o.ui_snapshot();check(bounded&&bounded->button_count==256&&bounded->axis_count==64&&bounded->hat_count==16);
 app::ValidationObservation attitude;
 input::UnifiedPhysicalInputFrame motion;motion.valid=true;motion.timestamp_ns=1;motion.capabilities.gyro=true;motion.capabilities.accel=true;
 input::SensorSample sample;sample.accel={0,9.80665f,0};sample.gyro={0,1,0};sample.timing=input::SensorTiming::DeviceClockAnchored;
 for(unsigned i=0;i<=100;++i){sample.measurement_time=input::SensorMeasurementTime{1000000ull+i*10000000ull,1};motion.sensor_samples={sample};attitude.unified(motion);}
 auto q=attitude.ui_snapshot();check(q&&q->orientation_valid&&std::abs(q->orientation[0]-std::cos(.5))<1e-5&&std::abs(q->orientation[2]-std::sin(.5))<1e-5);
 for(unsigned i=0;i<100;++i)check(attitude.ui_snapshot()->orientation==q->orientation);
 attitude.unified(motion);check(attitude.ui_snapshot()->orientation==q->orientation);
 sample.gyro={0,0,0};sample.measurement_time->timestamp_ns+=10000000;motion.sensor_samples={sample};attitude.unified(motion);check(attitude.ui_snapshot()->orientation==q->orientation);
 sample.measurement_time->segment=2;motion.sensor_samples={sample};attitude.unified(motion);check(std::abs(attitude.ui_snapshot()->orientation[0]-1)<1e-6);
 sample.measurement_time.reset();motion.sensor_samples={sample};attitude.unified(motion);check(!attitude.ui_snapshot()->orientation_valid);
 o.allow_multi_source(true);check(!o.ui_snapshot());
 std::cout<<"snapshot identity, latest state, latched short edge, bounds, multi-source refusal PASS\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what();return 1;}}
