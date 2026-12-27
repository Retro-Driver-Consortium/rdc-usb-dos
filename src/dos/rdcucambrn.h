/* rdcucambrn.h - the camera part's own names for its entries (design record
   0055, section 6), so that the names the base calls are the base's
   (rdcucambb.c). Given to the part's units by the build (wcc386 -fi); the host
   tests of those units do not use it.

   Written new in rdc-usb-dos; not from WINUSB. */
#ifndef RDCUCAMBRN_H
#define RDCUCAMBRN_H

#define RDCU_CAM_AS_PART         /* rdcu_api_camera is the base's */
#define rdcu_cam_call        rdcux_rdcu_cam_call
#define rdcu_camh_gone       rdcux_rdcu_camh_gone
#define rdcu_camh_register   rdcux_rdcu_camh_register
#define rdcu_camh_service    rdcux_rdcu_camh_service

#endif /* RDCUCAMBRN_H */
