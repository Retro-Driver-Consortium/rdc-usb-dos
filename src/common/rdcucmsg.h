
/* Camera class name and log messages, their wording settled (record 0036, section 11.8). */
#ifndef RDCUCMSG_H
#define RDCUCMSG_H

#define RDCU_CAM_CLASS_NAME "video"
#define RDCU_CAM_LOG_TIME "dos: camera mode needs %lu ms of queue, the controller granted %lu ms; see /RTC\n"
#define RDCU_CAM_LOG_TIMING "dos: camera mode does not fit the service timing; see /RTC\n"
#define RDCU_CAM_LOG_IDLE "dos: stopping camera stream after 10 seconds without a frame request\n"
#define RDCU_CAM_LOG_POOL "dos: camera mode does not fit the pool; build maximum /POOL:%lu\n"
#define RDCU_CAM_LOG_POOL_MOST "dos: camera mode does not fit the pool, which is at its build maximum\n"

#endif
