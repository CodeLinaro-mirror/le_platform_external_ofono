/******************************************************************************

                      M M _ C L I E N T . H

Copyright (c) 2017, The Linux Foundation. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above
      copyright notice, this list of conditions and the following
      disclaimer in the documentation and/or other materials provided
      with the distribution.
    * Neither the name of The Linux Foundation nor the names of its
      contributors may be used to endorse or promote products derived
      from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED "AS IS" AND ANY EXPRESS OR IMPLIED
WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT
ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS
BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

******************************************************************************/
#ifdef FEATURE_DATAOSS_TARGET_MCTM
/*============================================================================
                             INCLUDE FILES
============================================================================*/

#include <stdint.h>
#include <stdlib.h>

/*============================================================================
                             COMMON DEFS
============================================================================*/

typedef enum
{
  MMCLIENT_NAD_INSTANCE_0,
  MMCLIENT_NAD_INSTANCE_1,
  MMCLIENT_NAD_INSTANCE_2
} mmclient_nad_inst_t;

typedef enum
{
  MMCLIENT_FAILURE,
  MMCLIENT_SUCCESS
} mmclient_status_t;

typedef void *mmclient_hndl_t;

/*============================================================================
                             NAD DEFS
============================================================================*/
/* Opaque handle to the NAD (Network Access Device) instance */
typedef mmclient_hndl_t mmclient_nad_hndl_t;

/* System level indications */
typedef enum
{
  MMCLIENT_SYS_IND_OOS,
  MMCLIENT_SYS_IND_IS
} mmclient_sys_ind_t;

/* NAD status */
typedef enum
{
  MMCLIENT_NAD_STATUS_UNKNOWN,
  MMCLIENT_NAD_OFFLINE,
  MMCLIENT_NAD_ONLINE
} mmclient_nad_status_t;

typedef enum
{
  MMCLIENT_NAD_SYS_IND_TYPE,
  MMCLIENT_NAD_STATUS_IND_TYPE
} mmclient_nad_ind_type_t;

/* Information that will be received as part of the sys callback function */
typedef struct
{
  mmclient_nad_inst_t nad_inst;
  mmclient_nad_ind_type_t ind_type;
  union
  {
    mmclient_sys_ind_t     sys_ind;
    mmclient_nad_status_t  nad_status;
  } data;
} mmclient_sys_ind_info_t;

/* Callback function which will receive status of a particular NAD instance
   ex. Modem out-of-service, modem in-service, NAD is offline, NAD is online*/
typedef void (*mmclient_sys_cb_func_t)(mmclient_sys_ind_info_t *, void *);

/* Callback information */
typedef struct
{
  mmclient_sys_cb_func_t   cb;
  void                     *userdata;
} mmclient_sys_cb_info_t;

/*===========================================================================
  FUNCTION  mmclient_get_num_nad_instances
===========================================================================*/
/*!
@brief
  Function to query the number of configured NAD instances

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg *num_nads - will be filled with the number of configured NAD instances
*/
/*=========================================================================*/
mmclient_status_t mmclient_get_num_nad_instances
(
  uint32_t *num_nads
);

/*===========================================================================
  FUNCTION  mmclient_get_nad_handle
===========================================================================*/
/*!
@brief
  Function to get a handle for the specified NAD instance

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nad_inst - NAD instance to connect
@arg *cb_info - Callback information

@note
  Dependencies
    - mmclient_get_num_nad_instances() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_nad_hndl_t mmclient_get_nad_handle
(
  mmclient_nad_inst_t    nad_inst,
  mmclient_sys_cb_info_t *cb_info
);

/*===========================================================================
  FUNCTION  mmclient_get_nad_status
===========================================================================*/
/*!
@brief
  Function to query current status of a given NAD

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nad_hndl    - NAD handle
@arg *nad_status - status of the NAD will be filled here

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_get_nad_status
(
  mmclient_nad_hndl_t   nad_hndl,
  mmclient_nad_status_t *nad_status
);

/*===========================================================================
  FUNCTION  mmclient_release_nad_handle
===========================================================================*/
/*!
@brief
  Function to release a particular NAD reference

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nad_hndl - NAD handle to release

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_release_nad_handle
(
  mmclient_nad_hndl_t nad_hndl
);

/*============================================================================
                             DATA CONTROL DEFS
============================================================================*/

#define MMCLIENT_MAX_ADDR_INFO    (10)
#define MMCLIENT_MAX_IFACE_NAME_LEN (12)
#define MMCLIENT_IPV6_ADDR_SIZE   (16)
#define MMCLIENT_MAX_STR_LEN      (512)
#define MMCLIENT_MAX_APN_LEN      (MMCLIENT_MAX_STR_LEN)
#define MMCLIENT_MAX_USERNAME_LEN (MMCLIENT_MAX_STR_LEN)
#define MMCLIENT_MAX_PASSWORD_LEN (MMCLIENT_MAX_STR_LEN)

#define MMCLIENT_STR_V4_BUF_SIZE     (16)
#define MMCLIENT_STR_V6_BUF_SIZE     (43)

typedef mmclient_hndl_t mmclient_data_hndl_t;
typedef uint32_t mmclient_ce_code_t;

typedef enum
{
  MMCLIENT_IP_FAMILY_V4,
  MMCLIENT_IP_FAMILY_V6,
  MMCLIENT_IP_FAMILY_V4V6
} mmclient_ip_family_t;

typedef enum
{
  MMCLIENT_TECH_PREF_NONE,
  MMCLIENT_TECH_PREF_3GPP2,
  MMCLIENT_TECH_PREF_3GPP
} mmclient_tech_pref_t;

typedef enum
{
  MMCLIENT_AUTH_PREF_NONE,
  MMCLIENT_AUTH_PREF_PAP,
  MMCLIENT_AUTH_PREF_CHAP,
  MMCLIENT_AUTH_PREF_PAP_CHAP
} mmclient_auth_pref_t;

typedef enum
{
  MMCLIENT_DATA_EVT_INVALID,
  MMCLIENT_DATA_EVT_NET_IS_CONN,       /* Call connected */
  MMCLIENT_DATA_EVT_NET_NO_NET,        /* Call disconnected */
  MMCLIENT_DATA_EVT_NET_RECONFIGURED,  /* Existing call address was reconfigured */
  MMCLIENT_DATA_EVT_NET_NEWADDR,       /* A new address was added on an existing call */
  MMCLIENT_DATA_EVT_NET_DELADDR,       /* Address was removed from the interface */
  MMCLIENT_DATA_EVT_MAX
} mmclient_data_call_evt_t;

typedef enum
{
  MMCLIENT_CE_TYPE_UNKNOWN,
  MMCLIENT_CE_TYPE_MOBILE_IP,
  MMCLIENT_CE_TYPE_INTERNAL,
  MMCLIENT_CE_TYPE_CALL_MANAGER_DEFINED,
  MMCLIENT_CE_TYPE_3GPP_SPEC_DEFINED,
  MMCLIENT_CE_TYPE_PPP,
  MMCLIENT_CE_TYPE_EHRPD,
  MMCLIENT_CE_TYPE_IPV6
} mmclient_ce_reason_t;

typedef enum
{
  MMCLIENT__DATA_BEARER_TECH_UNKNOWN,       /* Unknown bearer. */

  /* CDMA related data bearer technologies */
  MMCLIENT_DATA_BEARER_TECH_CDMA_1X,       /* 1X technology. */
  MMCLIENT_DATA_BEARER_TECH_EVDO_REV0,     /* CDMA Rev 0. */
  MMCLIENT_DATA_BEARER_TECH_EVDO_REVA,     /* CDMA Rev A. */
  MMCLIENT_DATA_BEARER_TECH_EVDO_REVB,     /* CDMA Rev B. */
  MMCLIENT_DATA_BEARER_TECH_EHRPD,         /* EHRPD. */
  MMCLIENT_DATA_BEARER_TECH_HRPD,          /* HRPD */

  /* UMTS related data bearer technologies */
  MMCLIENT_DATA_BEARER_TECH_WCDMA,         /* WCDMA. */
  MMCLIENT_DATA_BEARER_TECH_GPRS,          /* GPRS. */
  MMCLIENT_DATA_BEARER_TECH_HSDPA,         /* HSDPA. */
  MMCLIENT_DATA_BEARER_TECH_HSUPA,         /* HSUPA. */
  MMCLIENT_DATA_BEARER_TECH_EDGE,          /* EDGE. */
  MMCLIENT_DATA_BEARER_TECH_LTE,           /* LTE. */
  MMCLIENT_DATA_BEARER_TECH_HSDPA_PLUS,    /* HSDPA+. */
  MMCLIENT_DATA_BEARER_TECH_DC_HSDPA_PLUS, /* DC HSDPA+. */
  MMCLIENT_DATA_BEARER_TECH_HSPA,          /* HSPA */
  MMCLIENT_DATA_BEARER_TECH_64_QAM,        /* 64 QAM. */
  MMCLIENT_DATA_BEARER_TECH_TDSCDMA,       /* TD-SCDMA. */
  MMCLIENT_DATA_BEARER_TECH_GSM            /* GSM. */
} mmclient_data_bearer_tech_t;

typedef struct
{
  mmclient_ip_family_t ip_family;
  mmclient_tech_pref_t tech_pref;
  mmclient_auth_pref_t auth_pref;
  unsigned char                 apn_name[MMCLIENT_MAX_APN_LEN];
  unsigned char                 user_name[MMCLIENT_MAX_USERNAME_LEN];
  unsigned char                 password[MMCLIENT_MAX_PASSWORD_LEN];
} mmclient_call_params_t;

typedef struct
{
  uint32_t ip_type; /* AF_INET or AF_INET6 */
  union
  {
    uint32_t ipv4;
    uint8_t  ipv6[MMCLIENT_IPV6_ADDR_SIZE];
  } addr;
} mmclient_ip_addr_t;

typedef struct
{
  mmclient_ip_addr_t iface_addr;
  uint32_t           iface_mask;
  mmclient_ip_addr_t gtwy_addr;
  uint32_t           gtwy_mask;
  mmclient_ip_addr_t dnsp_addr;
  mmclient_ip_addr_t dnss_addr;
} mmclient_addr_info_t;

typedef struct
{
  unsigned char      iface[MMCLIENT_MAX_IFACE_NAME_LEN+1];
  uint32_t           num_addrs;
  uint32_t           valid_v4;
  uint32_t           valid_v6;

  /*V4*/
  uint32_t           ip_type_v4;
  unsigned char      iface_addr_v4[MMCLIENT_STR_V4_BUF_SIZE];
  uint32_t           iface_mask_v4;
  unsigned char      gtwy_addr_v4[MMCLIENT_STR_V4_BUF_SIZE];
  uint32_t           gtwy_mask_v4;
  unsigned char      dnsp_addr_v4[MMCLIENT_STR_V4_BUF_SIZE];
  unsigned char      dnss_addr_v4[MMCLIENT_STR_V4_BUF_SIZE];

  /*V6*/
  uint32_t           ip_type_v6;
  unsigned char      iface_addr_v6[MMCLIENT_STR_V6_BUF_SIZE];
  uint32_t           iface_mask_v6;
  unsigned char      gtwy_addr_v6[MMCLIENT_STR_V6_BUF_SIZE];
  uint32_t           gtwy_mask_v6;
  unsigned char      dnsp_addr_v6[MMCLIENT_STR_V6_BUF_SIZE];
  unsigned char      dnss_addr_v6[MMCLIENT_STR_V6_BUF_SIZE];

} mmclient_call_info_formatter_t;

typedef struct
{
  unsigned char      *iface;
  uint32_t           num_addrs;
  uint32_t           valid_v4;
  uint32_t           valid_v6;

  /*V4*/
  uint32_t           ip_type_v4;
  unsigned char      *iface_addr_v4;
  uint32_t           iface_mask_v4;
  unsigned char      *gtwy_addr_v4;
  uint32_t           gtwy_mask_v4;
  unsigned char      *dnsp_addr_v4;
  unsigned char      *dnss_addr_v4;

  /*V6*/
  uint32_t           ip_type_v6;
  unsigned char      *iface_addr_v6;
  uint32_t           iface_mask_v6;
  unsigned char      *gtwy_addr_v6;
  uint32_t           gtwy_mask_v6;
  unsigned char      *dnsp_addr_v6;
  unsigned char      *dnss_addr_v6;

} mmclient_call_info_formatter_ptr_t;


typedef struct
{
  unsigned char         iface[MMCLIENT_MAX_IFACE_NAME_LEN+1];
  uint32_t              num_addrs;
  mmclient_addr_info_t  addrs[MMCLIENT_MAX_ADDR_INFO];
} mmclient_call_info_t;

typedef struct
{
  mmclient_ce_reason_t  type;
  mmclient_ce_code_t    code;
} mmclient_ce_info_t;

typedef struct
{
  mmclient_ip_family_t  ip_family;
  mmclient_ce_info_t    ip4;
  mmclient_ce_info_t    ip6;
} mmclient_call_end_reason_t;

typedef void (*mmclient_data_cb_func_t)
(
  mmclient_data_hndl_t *data_hndl,
  void* user_data,
  mmclient_data_call_evt_t evt
);

/*===========================================================================
  FUNCTION  mmclient_data_get_srvc_hndl
===========================================================================*/
/*!
@brief
  Used to get data service handle. This handle can be used by the caller
  to exercise data service functionalities. The data handle will be tied
  to the specified NAD handle. The user needs to pass in a callback
  function in order to receive notifications about the call state
  ex. connection, disconnected etc

@return
  mmclient_data_hndl_t reference

@arg nad_hndl - NAD handle
@arg cb - Callback function to return events related to call state
@arg user_data - any information the client wants to pass along

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_data_hndl_t mmclient_data_get_srvc_hndl
(
  mmclient_nad_hndl_t      nad_hndl,
  mmclient_data_cb_func_t  cb,
  void                     *user_data
);

/*===========================================================================
  FUNCTION  mmclient_data_start_call
===========================================================================*/
/*!
@brief
  Used to trigger a data call. The data handle would be tied to a specific
  NAD so the call also will be brought up on that specific NAD. The caller
  will pass in the call parameters on which the call needs to be brought up

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg data_hndl - Data call handle
@arg call_params - call parameters

@note
  Dependencies
    - mmclient_data_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_data_start_call
(
  mmclient_data_hndl_t   data_hndl,
  mmclient_call_params_t *call_params
);

/*===========================================================================
  FUNCTION  mmclient_data_stop_call
===========================================================================*/
/*!
@brief
  This function can be used to stop a data call

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg data_hndl - Data call handle

@note
  Dependencies
    - mmclient_data_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_data_stop_call
(
  mmclient_data_hndl_t data_hndl
);

/*===========================================================================
  FUNCTION  mmclient_data_get_call_info
===========================================================================*/
/*!
@brief
  Function used for querying the call information

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg data_hndl - Data call handle
@arg *call_info - call information

@note
  Dependencies
    - mmclient_data_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_data_get_call_info
(
  mmclient_data_hndl_t data_hndl,
  mmclient_call_info_t *call_info
);

/*===========================================================================
  FUNCTION  mmclient_data_release_srvc_hndl
===========================================================================*/
/*!
@brief
  Function used to release the data service handle

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg data_hndl - Data call handle

@note
  Dependencies
    - mmclient_data_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_data_release_srvc_hndl
(
  mmclient_data_hndl_t data_hndl
);

/*===========================================================================
  FUNCTION  mmclient_data_get_call_end_reason
===========================================================================*/
/*!
@brief
  Function used to query call end information

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg data_hndl - Data call handle
@arg ce - out param for passing call end reason information

@note
  Dependencies
    - mmclient_data_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_data_get_call_end_reason
(
  mmclient_data_hndl_t       data_hndl,
  mmclient_call_end_reason_t *ce
);

/*===========================================================================
  FUNCTION  mmclient_data_get_current_bearer_tech
===========================================================================*/
/*!
@brief
  Function used to query current bearer technology

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg data_hndl - Data call handle
@arg bt - out param for passing bearer tech information

@note
  Dependencies
    - mmclient_data_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_data_get_current_bearer_tech
(
  mmclient_data_hndl_t        data_hndl,
  mmclient_data_bearer_tech_t *bt
);

/*============================================================================
                       PROFILE MANAGEMENT DEFS
============================================================================*/
typedef struct
{
  mmclient_ip_family_t  ip_family;
  mmclient_tech_pref_t  tech_pref;
  mmclient_auth_pref_t  auth_pref;
  unsigned char                  apn_name[MMCLIENT_MAX_APN_LEN];
  unsigned char                  user_name[MMCLIENT_MAX_USERNAME_LEN];
  unsigned char                  password[MMCLIENT_MAX_PASSWORD_LEN];
} mmclient_profile_params_t;

typedef uint32_t mmclient_profile_id_t;

/*===========================================================================
  FUNCTION  mmclient_profile_query
===========================================================================*/
/*!
@brief
  Function used to lookup a modem profile based on provided parameters

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nad_hndl - NAD handle
@arg *profile_params - Profile parameters that will be used in the
                       lookup
@arg *prof_num - Profile number if found

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_profile_query
(
  mmclient_nad_hndl_t       nad_hndl,
  mmclient_profile_params_t *profile_params,
  mmclient_profile_id_t     *prof_num
);

/*===========================================================================
  FUNCTION  mmclient_profile_create
===========================================================================*/
/*!
@brief
  Function used to create a modem profile

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nad_hndl - NAD handle
@arg *profile_params - Profile parameters that will be used in creation
@arg *prof_num - Profile number if created successfully

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_profile_create
(
  mmclient_nad_hndl_t        nad_hndl,
  mmclient_profile_params_t  *profile_params,
  mmclient_profile_id_t      *prof_num
);

/*===========================================================================
  FUNCTION  mmclient_profile_delete
===========================================================================*/
/*!
@brief
  Function used to delete a modem profile

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nad_hndl - NAD handle
@arg *prof_num - Profile number to be deleted

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_profile_delete
(
  mmclient_nad_hndl_t    nad_hndl,
  mmclient_profile_id_t  prof_num
);

/*===========================================================================
  FUNCTION  mmclient_profile_modify
===========================================================================*/
/*!
@brief
  Function used to modify an existing profile

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nad_hndl - NAD handle
@arg *prof_num - Profile number to modify
@arg *new_profile_params - new profile parameters

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_profile_modify
(
  mmclient_nad_hndl_t        nad_hndl,
  mmclient_profile_id_t      prof_num,
  mmclient_profile_params_t  *new_profile_params
);

/*===========================================================================
  FUNCTION  mmclient_profile_set_initial_attach
===========================================================================*/
/*!
@brief
  Function used to set initial attach profile

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nad_hndl - NAD handle
@arg *prof_num - Profile num used for initial attach

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_profile_set_initial_attach
(
  mmclient_nad_hndl_t    nad_hndl,
  mmclient_profile_id_t  prof_num
);

/*============================================================================
                          BANDWIDTH MANAGEMENT DEFS
============================================================================*/

typedef struct
{
  uint32_t  downlink_rate;
  uint32_t  confidence_level;
} mmclient_bw_ind_t;

typedef struct
{
  mmclient_nad_inst_t  inst;
  mmclient_bw_ind_t    ind;
} mmclient_bw_ind_info_t;

typedef void (*mmclient_bw_ind_cb_func_t)
(
  mmclient_bw_ind_info_t *info,
  void *user_data
);

typedef struct
{
  mmclient_bw_ind_cb_func_t  cb;
  mmclient_bw_ind_info_t     info;
  void                       *user_data;
} mmclient_bw_cb_info_t;

mmclient_status_t mmclient_bandwidth_register_ind
(
  mmclient_nad_hndl_t    nad_hndl,
  mmclient_bw_cb_info_t  *bw_cb
);

mmclient_status_t mmclient_bandwidth_query
(
  mmclient_nad_hndl_t     nad_hndl,
  mmclient_bw_ind_info_t  *bw_info
);

/*============================================================================
                        NETWORK MANAGEMENT DEFS
============================================================================*/
typedef mmclient_hndl_t mmclient_nw_reg_hndl_t;

#define MMCLIENT_MCC_LEN            (3)
#define MMCLIENT_MNC_LEN            MMCLIENT_MCC_LEN
#define MMCLIENT_OPERATOR_NAME_LEN  (63)
#define MMCLIENT_IMSI_LEN           (15)
#define MMCLIENT_SPN_LEN            (15)

typedef uint32_t mmclient_nw_reg_validity_mask_t;

#define MMCLIENT_NW_REG_MODE_MASK             0x01
#define MMCLIENT_NW_REG_STATUS_MASK           0x02
#define MMCLIENT_NW_REG_LAC_MASK              0x04
#define MMCLIENT_NW_REG_CELL_ID_MASK          0x08
#define MMCLIENT_NW_REG_MCC_MASK              0x10
#define MMCLIENT_NW_REG_MNC_MASK              0x20
#define MMCLIENT_NW_REG_TECH_MASK             0x40
#define MMCLIENT_NW_REG_OPERATOR_NAME_MASK    0x80
#define MMCLIENT_NW_REG_SIGNAL_STRENGTH_MASK  0x100

typedef enum
{
  MMCLIENT_NW_REG_MODE_AUTO,
  MMCLIENT_NW_REG_MODE_MANUAL
} mmclient_nw_reg_mode_t;

typedef enum
{
  MMCLIENT_NW_REG_STATUS_UNREGISTERED,
  MMCLIENT_NW_REG_STATUS_REGISTERED,
  MMCLIENT_NW_REG_STATUS_ROAMING,
  MMCLIENT_NW_REG_STATUS_SEARCHING,
  MMCLIENT_NW_REG_STATUS_DENIED,
  MMCLIENT_NW_REG_STATUS_UNKNOWN
} mmclient_nw_reg_status_t;

typedef enum
{
  MMCLIENT_NW_REG_TECH_MIN,
  MMCLIENT_NW_REG_TECH_GSM = MMCLIENT_NW_REG_TECH_MIN,
  MMCLIENT_NW_REG_TECH_EDGE,
  MMCLIENT_NW_REG_TECH_UMTS,
  MMCLIENT_NW_REG_TECH_HSPA,
  MMCLIENT_NW_REG_TECH_LTE,
  MMCLIENT_NW_REG_TECH_MAX = MMCLIENT_NW_REG_TECH_LTE
} mmclient_nw_reg_tech_t;

typedef uint16_t mmclient_nw_reg_lac_t;
typedef uint32_t mmclient_nw_reg_cell_id_t;
typedef int8_t   mmclient_nw_reg_signal_strength_t;

typedef struct
{
  mmclient_nw_reg_mode_t             mode;
  mmclient_nw_reg_status_t           status;
  mmclient_nw_reg_lac_t              lac;
  mmclient_nw_reg_cell_id_t          cell_id;
  mmclient_nw_reg_tech_t             technology;
  mmclient_nw_reg_signal_strength_t  signal_strength;
  char                               mcc[MMCLIENT_MCC_LEN+1];
  char                               mnc[MMCLIENT_MNC_LEN+1];
  char                               operator_name[MMCLIENT_OPERATOR_NAME_LEN+1];
} mmclient_nw_reg_properties_t;

typedef enum
{
  MMCLIENT_NW_REG_SEL_PREF_MANUAL,
  MMCLIENT_NW_REG_SEL_PREF_AUTO
} mmclient_nw_reg_system_sel_pref_t;

typedef struct
{
  mmclient_nw_reg_system_sel_pref_t system_sel_pref;
  char                              mcc[MMCLIENT_MCC_LEN+1];
  char                              mnc[MMCLIENT_MNC_LEN+1];
  mmclient_nw_reg_tech_t            technology;
} mmclient_nw_reg_register_network_info_t;

typedef uint32_t mmclient_nw_reg_radio_settings_tech_pref_t;

#define  MMCLIENT_NW_REG_TECH_PREF_ANY  0x1
#define  MMCLIENT_NW_REG_TECH_PREF_GSM  0x2
#define  MMCLIENT_NW_REG_TECH_PREF_UMTS 0x4
#define  MMCLIENT_NW_REG_TECH_PREF_LTE  0x8

typedef uint32_t mmclient_nw_reg_radio_settings_gsm_band_t;

#define  MMCLIENT_NW_REG_GSM_BAND_ANY   0x1
#define  MMCLIENT_NW_REG_GSM_BAND_850   0x2
#define  MMCLIENT_NW_REG_GSM_BAND_900P  0x4
#define  MMCLIENT_NW_REG_GSM_BAND_900E  0x8
#define  MMCLIENT_NW_REG_GSM_BAND_1800  0x10
#define  MMCLIENT_NW_REG_GSM_BAND_1900  0x20

typedef uint32_t mmclient_nw_reg_radio_settings_umts_band_t;

#define MMCLIENT_NW_REG_UMTS_BAND_ANY   0x1
#define MMCLIENT_NW_REG_UMTS_BAND_850   0x2
#define MMCLIENT_NW_REG_UMTS_BAND_900   0x4
#define MMCLIENT_NW_REG_UMTS_BAND_1700  0x8
#define MMCLIENT_NW_REG_UMTS_BAND_1900  0x10
#define MMCLIENT_NW_REG_UMTS_BAND_2100  0x20

typedef uint32_t mmclient_nw_reg_radio_setting_validity_mask_t;

#define MMCLIENT_RADIO_SETTING_TECH_PREF_MASK  0x1
#define MMCLIENT_RADIO_SETTING_GSM_BAND_MASK   0x2
#define MMCLIENT_RADIO_SETTING_UMTS_BAND_MASK  0x4

typedef struct
{
  mmclient_nw_reg_radio_setting_validity_mask_t  validity_mask;
  mmclient_nw_reg_radio_settings_tech_pref_t     tech_pref;
  mmclient_nw_reg_radio_settings_gsm_band_t      gsm_band;
  mmclient_nw_reg_radio_settings_umts_band_t     umts_band;
} mmclient_nw_reg_radio_settings_t;

typedef void (*mmclient_nw_reg_ind_cb_fn_t)
(
  mmclient_nw_reg_properties_t *nw_reg_properties,
  void* userdata
);

/*===========================================================================
  FUNCTION  mmclient_nw_reg_get_srvc_hndl
===========================================================================*/
/*!
@brief
  Used to get network registration service handle. This handle can be used
  by the caller to exercise network service related functionalities.

@return
  mmclient_nw_reg_hndl_t reference

@arg nad_hndl - Data call handle
@arg user_data - any information which the caller wants to pass along

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_nw_reg_hndl_t mmclient_nw_reg_get_srvc_hndl
(
  mmclient_nad_hndl_t  nad_hndl,
  void                 *user_data
);

/*===========================================================================
  FUNCTION  mmclient_nw_reg_release_srvc_hndl
===========================================================================*/
/*!
@brief
  Release the network service handle

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nw_reg_hndl - Network registration handle

@note
  Dependencies
    - mmclient_nw_reg_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_nw_reg_release_srvc_hndl
(
  mmclient_nw_reg_hndl_t nw_reg_hndl
);

/*===========================================================================
  FUNCTION  mmclient_nw_reg_properties_register_ind
===========================================================================*/
/*!
@brief
  Function to register for network service related indications

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nw_reg_hndl - Network registration handle
@arg cb_fn - Callback to be invoked when one of the registered events happen
@arg validity_mask - bitmask to indicate which indications caller is
                     interested in
@arg *user_data - any information user wishes to pass along

@note
  Dependencies
    - mmclient_nw_reg_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_nw_reg_properties_register_ind
(
  mmclient_nw_reg_hndl_t          nw_reg_hndl,
  mmclient_nw_reg_ind_cb_fn_t     cb_fn,
  mmclient_nw_reg_validity_mask_t validity_mask,
  void*                           user_data
);

/*===========================================================================
  FUNCTION  mmclient_nw_reg_get_properties
===========================================================================*/
/*!
@brief
  Function to query for the registered network properties

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nw_reg_hndl - Network registration handle
@arg *nw_reg_properties - out param which will get filled with the
                          network properties

@note
  Dependencies
    - mmclient_nw_reg_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_nw_reg_get_properties
(
  mmclient_nw_reg_hndl_t       nw_reg_hndl,
  mmclient_nw_reg_properties_t *nw_reg_properties
);

/*===========================================================================
  FUNCTION  mmclient_nw_reg_register_network
===========================================================================*/
/*!
@brief
  Function to register to a particular network

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nw_reg_hndl - Network registration handle
@arg *register_network_info - Information about the network to register to

@note
  Dependencies
    - mmclient_nw_reg_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_nw_reg_register_network
(
  mmclient_nw_reg_hndl_t                  nw_reg_hndl,
  mmclient_nw_reg_register_network_info_t *register_network_info
);

/*===========================================================================
  FUNCTION  mmclient_nw_reg_get_operator
===========================================================================*/
/*!
@brief
  Function to get the current operator

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nw_reg_hndl - Network registration handle
@arg *curr_operator - information about the current operator will be
                      filled here

@note
  Dependencies
    - mmclient_nw_reg_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_nw_reg_get_operator
(
  mmclient_nw_reg_hndl_t  nw_reg_hndl,
  mmclient_nw_reg_properties_t *curr_operator
);

/*===========================================================================
  FUNCTION  mmclient_nw_reg_scan_operators
===========================================================================*/
/*!
@brief
  Function to scan for all the available operators in the system

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nw_reg_hndl - Network registration handle
@arg *operators - array which will be filled with operators information
@arg *num_operators - in/out param which is set to the size of the array

@note
  Dependencies
    - mmclient_nw_reg_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_nw_reg_scan_operators
(
  mmclient_nw_reg_hndl_t       nw_reg_hndl,
  mmclient_nw_reg_properties_t *operators,
  size_t                       *num_operators
);

/*===========================================================================
  FUNCTION  mmclient_nw_reg_get_radio_settings
===========================================================================*/
/*!
@brief
  Function to get radio settings

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nw_reg_hndl - Network registration handle
@arg *radio_settings - current radio settings

@note
  Dependencies
    - mmclient_nw_reg_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_nw_reg_get_radio_settings
(
  mmclient_nw_reg_hndl_t           nw_reg_hndl,
  mmclient_nw_reg_radio_settings_t *radio_settings
);

/*===========================================================================
  FUNCTION  mmclient_nw_reg_set_radio_settings
===========================================================================*/
/*!
@brief
  Function to get radio settings

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nw_reg_hndl - Network registration handle
@arg *radio_settings - current radio settings

@note
  Dependencies
    - mmclient_nw_reg_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_nw_reg_set_radio_settings
(
  mmclient_nw_reg_hndl_t            nw_reg_hndl,
  mmclient_nw_reg_radio_settings_t  *radio_settings
);

/* Attached APIs */
typedef enum
{
  MMCLIENT_ATTACH,
  MMCLIENT_DETACH
} mmclient_attach_t;

/*===========================================================================
  FUNCTION  mmclient_attach_get_status
===========================================================================*/
/*!
@brief
  Function to get the current network attach status

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nad_hndl - Network registration handle
@arg *attach_info - attach information out param

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_attach_get_status
(
  mmclient_nad_hndl_t  nad_hndl,
  mmclient_attach_t    *attach_info
);

/*===========================================================================
  FUNCTION  mmclient_attach_set_attach
===========================================================================*/
/*!
@brief
  Function to initiate attach

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg nad_hndl - Network registration handle
@arg attach_info - attach information

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_attach_set_attach
(
  mmclient_nad_hndl_t  nad_hndl,
  mmclient_attach_t    attach_info
);

/*============================================================================
                        SIM MANAGEMENT DEFS
============================================================================*/
typedef mmclient_hndl_t mmclient_sim_hndl_t;

#define MMCLIENT_UIM_PIN_MAX_LEN   (8)

typedef enum
{
  UIM_PIN_ID_1,
  UIM_PIN_ID_2,
  UIM_PIN_ID_UNIVERSAL,
  UIM_PIN_ID_HIDDEN_KEY
} mmclient_sim_pin_type_t;

typedef enum
{
  UIM_PIN_OPERATION_DISABLE,
  UIM_PIN_OPERATION_ENABLE
} mmclient_sim_pin_lock_operation_t;

typedef enum
{
  MMCLIENT_SIM_ABSENT,
  MMCLIENT_SIM_PRESENT,
  MMCLIENT_SIM_LOCKED_OUT,
  MMCLIENT_SIM_READY,
  MMCLIENT_SIM_RESETTING,
  MMCLIENT_SIM_UNKNOWN /* Not one of the above states */
} mmclient_sim_availability_t;

typedef struct
{
  mmclient_sim_pin_type_t           type;
  mmclient_sim_pin_lock_operation_t pin_operation;
  uint8_t                           pin_len;
  char                              pin[MMCLIENT_UIM_PIN_MAX_LEN];
} mmclient_sim_lock_pin_info_t;

typedef struct
{
  mmclient_sim_pin_type_t type;
  uint8_t                 old_pin_len;
  char                    old_pin[MMCLIENT_UIM_PIN_MAX_LEN];
  uint8_t                 new_pin_len;
  char                    new_pin[MMCLIENT_UIM_PIN_MAX_LEN];
} mmclient_sim_change_pin_info_t;

typedef struct
{
  mmclient_sim_pin_type_t type;
  uint8_t                 puk_len;
  char                    puk[MMCLIENT_UIM_PIN_MAX_LEN];
  uint8_t                 new_pin_len;
  char                    new_pin[MMCLIENT_UIM_PIN_MAX_LEN];
} mmclient_sim_reset_pin_info_t;

typedef struct
{
  mmclient_sim_pin_type_t type;
  uint8_t                 pin_len;
  char                    pin[MMCLIENT_UIM_PIN_MAX_LEN];
} mmclient_sim_enter_pin_info_t;


typedef uint32_t mmclient_sim_pin_req_mask_t;

#define MMCLIENT_SIM_PIN1_REQ_MASK       0x1
#define MMCLIENT_SIM_PUK1_REQ_MASK       0x2
#define MMCLIENT_SIM_UNIV_PIN_REQ_MASK   0x4 /* Universal Pin is required */
#define MMCLIENT_SIM_UNKNOWN_REQ_MASK    0x8

typedef uint32_t mmclient_sim_pin_type_mask_t;

#define MMCLIENT_SIM_PIN1_LOCKED_MASK       0x1
#define MMCLIENT_SIM_PIN2_LOCKED_MASK       0x2
#define MMCLIENT_SIM_UNIV_PIN_LOCKED_MASK   0x4 /* Universal Pin is locked */
#define MMCLIENT_SIM_HIDDEN_KEY_LOCKED_MASK 0x8

typedef uint32_t mmclient_sim_properties_validity_mask_t;

#define MMCLIENT_SIM_CARD_PRESENT_MASK   0x1
#define MMCLIENT_SIM_IMSI_MASK           0x2
#define MMCLIENT_SIM_MCC_MASK            0x4
#define MMCLIENT_SIM_MNC_MASK            0x8
#define MMCLIENT_SUB_NUMBERS_MASK        0x10
#define MMCLIENT_PREF_LANG_MASK          0x20
/* Not supported yet */
#define MMCLIENT_SERVICE_PROVIDER_NAME_MASK         0x40
#define MMCLIENT_SERVICE_NUMS_MASK                  0x80
#define MMCLIENT_PIN_REQUIRED_MASK                  0x100
#define MMCLIENT_LOCKED_PINS_MASK                   0x200
#define MMCLIENT_CARD_IDENTIFIER_MASK               0x400
#define MMCLIENT_FIXED_DAILING_MASK                 0x800
#define MMCLIENT_BARRED_DAILING_MASK                0x1000
#define MMCLIENT_SIM_RETRIES_MASK                   0x2000

#define MMCLIENT_SIM_SUB_NUM_MAX_DIGITS   (20) /* Dialing numbers can be up to 20 digits */
#define MMCLIENT_SIM_SUB_NUMS_MAX_COUNT   (15) /* Todo: check this: at most 15 subscription numbers */
#define MMCLIENT_SIM_SRVC_NUM_MAX_DIGITS  (20) /* Dialing numbers can be up to 20 digits */
#define MMCLIENT_SIM_SRVC_NUMS_MAX_COUNT  (15) /* Todo: check this: at most 15 service numbers */
#define MMCLIENT_SIM_SPN_LEN              (15)
#define MMCLIENT_SIM_MAX_PREF_LANG_LEN    (15)
#define MMCLIENT_SIM_MAX_SRVC_NUM_LEN     (16)
#define MMCLIENT_SIM_MAX_PINS             (16)
#define MMCLIENT_SIM_ICCID_LEN            (10)

typedef struct
{
  uint8_t upin_retries;
  uint8_t upuk_retries;
  uint8_t pin1_retries;
  uint8_t puk1_retries;
  uint8_t pin2_retries;
  uint8_t puk2_retries;
} mmclient_sim_retry_pin_info_t;

typedef struct
{
  mmclient_sim_availability_t availability;
  char                        imsi[MMCLIENT_IMSI_LEN+1];
  char                        mcc[MMCLIENT_MCC_LEN+1];
  char                        mnc[MMCLIENT_MNC_LEN+1];
  char                        *subscription_numbers; /* Todo: make this a 2d array */
  uint16_t                    subscription_numbers_len;
  char                        *pref_language;
  uint16_t                    pref_language_len;
} mmclient_sim_properties_t;

typedef struct
{
  mmclient_sim_availability_t availability;
  char                        *imsi;
  char                        *mcc;
  char                        *mnc;
  char                        *subscription_numbers; /* Todo: make this a 2d array */
  uint16_t                    subscription_numbers_len;
  char                        *pref_language;
  uint16_t                    pref_language_len;
} mmclient_sim_properties_formatter_t;

typedef void (*mmclient_sim_cb_func_t)
(
  mmclient_sim_availability_t sim_avail,
  void* user_data
);

typedef void (*mmclient_sim_ind_cb_fn_t)
(
  mmclient_sim_properties_t *sim_properties,
  void* user_data
);

/*===========================================================================
  FUNCTION  mmclient_sim_get_srvc_hndl
===========================================================================*/
/*!
@brief
  Function to get handle for SIM service

@return
  mmclient_sim_hndl_t reference

@arg nad_hndl - NAD handle
@arg cb - callback function to receive indication about SIM status
@arg *user_data - any information the caller wants to pass through

@note
  Dependencies
    - mmclient_get_nad_handle() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_sim_hndl_t mmclient_sim_get_srvc_hndl
(
  mmclient_nad_hndl_t      nad_hndl,
  mmclient_sim_cb_func_t   cb,
  void                     *user_data
);

/*===========================================================================
  FUNCTION  mmclient_sim_release_srvc_hndl
===========================================================================*/
/*!
@brief
  Function to release SIM service handle

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg sim_hndl - SIM service handle

@note
  Dependencies
    - mmclient_sim_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_sim_release_srvc_hndl
(
   mmclient_sim_hndl_t sim_hndl
);

/*===========================================================================
  FUNCTION  mmclient_sim_enter_pin
===========================================================================*/
/*!
@brief
  Function to enter SIM pin

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg sim_hndl - SIM service handle
@arg *enter_pin_info - Information about SIM pin

@note
  Dependencies
    - mmclient_sim_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_sim_enter_pin
(
  mmclient_sim_hndl_t           sim_hndl,
  mmclient_sim_enter_pin_info_t *enter_pin_info
);

/*===========================================================================
  FUNCTION  mmclient_sim_change_pin
===========================================================================*/
/*!
@brief
  Function to change the PIN

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg sim_hndl - SIM service handle
@arg *reset_pin_info - New PIN information

@note
  Dependencies
    - mmclient_sim_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_sim_change_pin
(
  mmclient_sim_hndl_t            sim_hndl,
  mmclient_sim_change_pin_info_t *change_pin_info
);

/*===========================================================================
  FUNCTION  mmclient_sim_reset_pin
===========================================================================*/
/*!
@brief
  Function to reset SIM pin

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg sim_hndl - SIM service handle
@arg *reset_pin_info - New PIN information

@note
  Dependencies
    - mmclient_sim_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_sim_reset_pin
(
  mmclient_sim_hndl_t           sim_hndl,
  mmclient_sim_reset_pin_info_t *reset_pin_info
);

/*===========================================================================
  FUNCTION  mmclient_sim_set_pin_protection
===========================================================================*/
/*!
@brief
  Function to set PIN protection

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg sim_hndl - SIM service handle
@arg *lock_pin_info - PIN information

@note
  Dependencies
    - mmclient_sim_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_sim_set_pin_protection
(
  mmclient_sim_hndl_t          sim_hndl,
  mmclient_sim_lock_pin_info_t *lock_pin_info
);

/*===========================================================================
  FUNCTION  mmclient_sim_get_properties
===========================================================================*/
/*!
@brief
  Function to get SIM properties

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg sim_hndl - SIM service handle
@arg *sim_properties - SIM properties

@note
  Dependencies
    - mmclient_sim_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_sim_get_properties
(
  mmclient_sim_hndl_t sim_hndl,
  mmclient_sim_properties_t *sim_properties
);

/*===========================================================================
  FUNCTION  mmclient_sim_register_ind
===========================================================================*/
/*!
@brief
  Function to register for SIM related indications

@return
  MMCLIENT_SUCCESS
  MMCLIENT_FAILURE

@arg sim_hndl - SIM service handle
@arg cb_fn - callback function to listen for SIM related indications
@arg validity_mask - bitmask to identify the indications caller is
                     interested in
@arg user_data - Any information user wants to pass

@note
  Dependencies
    - mmclient_sim_get_srvc_hndl() should have been called

  Side-effects
    - None
*/
/*=========================================================================*/
mmclient_status_t mmclient_sim_register_ind
(
  mmclient_sim_hndl_t                     sim_hndl,
  mmclient_sim_ind_cb_fn_t                cb_fn,
  mmclient_sim_properties_validity_mask_t validity_mask,
  void*                                   user_data
);

/*=================================================================================
  FUNCTION: mmclient_init
=================================================================================*/
/*!
@brief
  Initialize client library
*/
/*===============================================================================*/
mmclient_status_t mmclient_init(void);

/*=================================================================================
  FUNCTION: mmclient_deinit
=================================================================================*/
/*!
@brief
  Cleanup the library resources
*/
/*===============================================================================*/
void mmclient_deinit(void);

#endif /* FEATURE_DATAOSS_TARGET_MCTM */
