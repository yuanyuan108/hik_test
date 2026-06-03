#ifndef __libdmc_record_h__
#define __libdmc_record_h__

extern int dmc_record_subscribe(int max_channel);
extern int dmc_record_unsubscribe(void);
extern int dmc_record_start(void);
extern int dmc_record_is_recording(void);

#endif /*__libdmc_record_h__*/
