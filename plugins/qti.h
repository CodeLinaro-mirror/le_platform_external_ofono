/*
 * Copyright (c) 2017, The Linux Foundation. All rights reserved.

 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted (subject to the limitations in the
 * disclaimer below) provided that the following conditions are met:

 * * Redistributions of source code must retain the above copyright
 *   notice, this list of conditions and the following disclaimer.

 * * Redistributions in binary form must reproduce the above
 *   copyright notice, this list of conditions and the following
 *   disclaimer in the documentation and/or other materials provided
 *   with the distribution.

 * * Neither the name of The Linux Foundation nor the names of its
 *   contributors may be used to endorse or promote products derived
 *   from this software without specific prior written permission.

 * NO EXPRESS OR IMPLIED LICENSES TO ANY PARTY'S PATENT RIGHTS ARE
 * GRANTED BY THIS LICENSE. THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT
 * HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
 * GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
 * IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 * OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
 * IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#ifndef _QTI_H_
#define _QTI_H_

#include <stdbool.h>
#include <stdint.h>
#include <glib.h>


#define FEATURE_DATAOSS_TARGET_MCTM
#include "mmclient.h"


#define QTIMODEM      "qtimodem"
#define QTIMODEM_TYPE "qti"

struct qti_data
{
    struct ofono_modem      *modem;
    mmclient_nad_inst_t     nad_inst;
    mmclient_nad_hndl_t     nad_handle;
    mmclient_nw_reg_hndl_t  reg_handle;
    mmclient_sys_ind_t      sys_ind;
    mmclient_nad_status_t   nad_status;
    struct ofono_netreg     *netreg;
    struct ofono_sim        *sim;
    int nad_handle_retries;
    int nad_status_retries;
    mmclient_sys_cb_info_t cb_info;
    ofono_bool_t ofono_online;
};

#define QTI_SUCCESS 0
#define QTI_FAILURE -1

typedef gboolean (*qti_retry_cb) (int result, gpointer user_data);

struct qti_retry_data {

    int *retries;
    int  maxRetries;
    int  timeout;
    char name[255];
    qti_retry_cb cb;
    GSourceFunc  func;
    gpointer     data;

    void* user_cb;
    void* user_data;
};

extern gboolean qti_retry_method(gpointer data);
extern gboolean qti_retry_method_invoke(struct qti_retry_data* retry_data);

typedef void (*qti_nw_reg_properties_change_cb)(struct ofono_netreg *netreg,
                mmclient_nw_reg_properties_t* const nw_reg_propertie, void *data);

extern ofono_bool_t qti_mmclient_nw_reg_properties_add_watch(struct ofono_netreg *netreg, unsigned int *id,
                    qti_nw_reg_properties_change_cb cb, void *data,
                    ofono_destroy_func destroy);

extern void qti_mmclient_nw_reg_properties_remove_watch(struct ofono_netreg *netreg, unsigned int *id);

extern int qti_get_operator(struct ofono_netreg *netreg, char* operator_name, size_t size);

#define MMCLIENT_INIT                           "mmclient_init"
#define MMCLIENT_GET_NUM_NAD_INSTANCES          "mmclient_get_num_nad_instances"
#define MMCLIENT_GET_NAD_HANDLE                 "mmclient_get_nad_handle"
#define MMCLIENT_RELEASE_NAD_HANDLE             "mmclient_release_nad_handle"
#define MMCLIENT_GET_NAD_STATUS                 "mmclient_get_nad_status"

#define MMCLIENT_DATA_GET_SRVC_HNDL             "mmclient_data_get_srvc_hndl"
#define MMCLIENT_DATA_START_CALL                "mmclient_data_start_call"
#define MMCLIENT_DATA_STOP_CALL                 "mmclient_data_stop_call"
#define MMCLIENT_DATA_GET_CALL_INFO             "mmclient_data_get_call_info"
#define MMCLIENT_DATA_RELEASE_SRVC_HNDL         "mmclient_data_release_srvc_hndl"
#define MMCLIENT_DATA_GET_CALL_END_REASON       "mmclient_data_get_call_end_reason"
#define MMCLIENT_DATA_GET_CURRENT_BEARER_TECH   "mmclient_data_get_current_bearer_tech"

#define MMCLIENT_PROFILE_QUERY                  "mmclient_profile_query"
#define MMCLIENT_PROFILE_CREATE                 "mmclient_profile_create"
#define MMCLIENT_PROFILE_DELETE                 "mmclient_profile_delete"
#define MMCLIENT_PROFILE_MODIFY                 "mmclient_profile_modify"
#define MMCLIENT_PROFILE_SET_INITIAL_ATTACH     "mmclient_profile_set_initial_attach"

#define MMCLIENT_BANDWIDTH_REGISTER_IND         "mmclient_bandwidth_register_ind"
#define MMCLIENT_BANDWIDTH_QUERY                "mmclient_bandwidth_query"

#define MMCLIENT_ATTACH_GET_STATUS              "mmclient_attach_get_status"
#define MMCLIENT_ATTACH_SET_ATTACH              "mmclient_attach_set_attach"

#define MMCLIENT_NW_REG_GET_SRVC_HNDL           "mmclient_nw_reg_get_srvc_hndl"
#define MMCLIENT_NW_REG_RELEASE_SRVC_HNDL       "mmclient_nw_reg_release_srvc_hndl"
#define MMCLIENT_NW_REG_PROPERTIES_REGISTER_IND "mmclient_nw_reg_properties_register_ind"
#define MMCLIENT_NW_REG_GET_PROPERTIES          "mmclient_nw_reg_get_properties"
#define MMCLIENT_NW_REG_REGISTER_NETWORK        "mmclient_nw_reg_register_network"
#define MMCLIENT_NW_REG_GET_OPERATOR            "mmclient_nw_reg_get_operator"
#define MMCLIENT_NW_REG_SCAN_OPERATORS          "mmclient_nw_reg_scan_operators"
#define MMCLIENT_NW_REG_GET_RADIO_SETTINGS      "mmclient_nw_reg_get_radio_settings"
#define MMCLIENT_NW_REG_SET_RADIO_SETTINGS      "mmclient_nw_reg_set_radio_settings"

#define MMCLIENT_SIM_GET_SRVC_HNDL              "mmclient_sim_get_srvc_hndl"
#define MMCLIENT_SIM_RELEASE_SRVC_HNDL          "mmclient_sim_release_srvc_hndl"
#define MMCLIENT_SIM_ENTER_PIN                  "mmclient_sim_enter_pin"
#define MMCLIENT_SIM_RESET_PIN                  "mmclient_sim_reset_pin"
#define MMCLIENT_SIM_SET_PIN_PROTECTION         "mmclient_sim_set_pin_protection"
#define MMCLIENT_SIM_GET_PROPERTIES             "mmclient_sim_get_properties"
#define MMCLIENT_SIM_REGISTER_IND               "mmclient_sim_register_ind"


void* get_func_mmclient(char* name);

#define MMCLIENT_FUNC_INVOKE(funcName, key) ((funcName)(get_func_mmclient(key)))

// MMCLIENT_INIT
typedef mmclient_status_t (*qti_mmclient_init)(void);

// MMCLIENT_GET_NUM_NAD_INSTANCES
typedef mmclient_status_t (*qti_mmclient_get_num_nad_instances)(uint32_t*);

// MMCLIENT_GET_NAD_HANDLE
typedef mmclient_nad_hndl_t (*qti_mmclient_get_nad_handle)(mmclient_nad_inst_t, mmclient_sys_cb_info_t*);

// MMCLIENT_RELEASE_NAD_HANDLE
typedef mmclient_status_t(*qti_mmclient_release_nad_handle)(mmclient_nad_hndl_t);

// MMCLIENT_GET_NAD_STATUS
typedef mmclient_status_t (*qti_mmclient_get_nad_status)(mmclient_nad_hndl_t, mmclient_nad_status_t*);

// MMCLIENT_DATA_GET_SRVC_HNDL
typedef mmclient_data_hndl_t (*qti_mmclient_data_get_srvc_hndl)(mmclient_nad_hndl_t, mmclient_data_cb_func_t, void*);

// MMCLIENT_DATA_START_CALL
typedef mmclient_status_t (*qti_mmclient_data_start_call)(mmclient_data_hndl_t, mmclient_call_params_t *);

// MMCLIENT_DATA_STOP_CALL
typedef mmclient_status_t (*qti_mmclient_data_stop_call)(mmclient_data_hndl_t);


// MMCLIENT_DATA_GET_CALL_INFO
typedef mmclient_status_t (*qti_mmclient_data_get_call_info)(mmclient_data_hndl_t, mmclient_call_info_t*);

// MMCLIENT_DATA_RELEASE_SRVC_HNDL
typedef mmclient_status_t (*qti_mmclient_data_release_srvc_hndl)(mmclient_data_hndl_t);

// MMCLIENT_DATA_GET_CALL_END_REASON
typedef mmclient_status_t (*qti_mmclient_data_get_call_end_reason)(mmclient_data_hndl_t, mmclient_call_end_reason_t*);

// MMCLIENT_DATA_GET_CURRENT_BEARER_TECH
typedef mmclient_status_t (*qti_mmclient_data_get_current_bearer_tech)(mmclient_data_hndl_t, mmclient_data_bearer_tech_t *);


// MMCLIENT_PROFILE_QUERY
typedef mmclient_status_t (*qti_mmclient_profile_query)(mmclient_nad_hndl_t, mmclient_profile_params_t *, mmclient_profile_id_t*);


// MMCLIENT_PROFILE_CREATE
typedef mmclient_status_t (*qti_mmclient_profile_create)(mmclient_nad_hndl_t, mmclient_profile_params_t*, mmclient_profile_id_t*);

// MMCLIENT_PROFILE_DELETE
typedef mmclient_status_t (*qti_mmclient_profile_delete)(mmclient_nad_hndl_t, mmclient_profile_id_t);

// MMCLIENT_PROFILE_MODIFY
typedef mmclient_status_t (*qti_mmclient_profile_modify)(mmclient_nad_hndl_t,mmclient_profile_id_t, mmclient_profile_params_t*);


// MMCLIENT_PROFILE_SET_INITIAL_ATTACH
typedef mmclient_status_t (*qti_mmclient_profile_set_initial_attach)(mmclient_nad_hndl_t, mmclient_profile_id_t);

// MMCLIENT_BANDWIDTH_REGISTER_IND
typedef mmclient_status_t (*qti_mmclient_bandwidth_register_ind)(mmclient_nad_hndl_t, mmclient_bw_cb_info_t*);


// MMCLIENT_BANDWIDTH_QUERY
typedef mmclient_status_t (*qti_mmclient_bandwidth_query)(mmclient_nad_hndl_t, mmclient_bw_ind_info_t*);


// MMCLIENT_ATTACH_GET_STATUS
typedef mmclient_status_t (*qti_mmclient_attach_get_status)(mmclient_nad_hndl_t, mmclient_attach_t*);

// MMCLIENT_ATTACH_SET_ATTACH
typedef mmclient_status_t (*qti_mmclient_attach_set_attach)(mmclient_nad_hndl_t, mmclient_attach_t);

// MMCLIENT_NW_REG_GET_SRVC_HNDL
typedef mmclient_nw_reg_hndl_t (*qti_mmclient_nw_reg_get_srvc_hndl)(mmclient_nad_hndl_t, void*);

// MMCLIENT_NW_REG_RELEASE_SRVC_HNDL
typedef mmclient_status_t (*qti_mmclient_nw_reg_release_srvc_hndl)( mmclient_nw_reg_hndl_t);

// MMCLIENT_NW_REG_PROPERTIES_REGISTER_IND
typedef mmclient_status_t (*qti_mmclient_nw_reg_properties_register_ind)
            (mmclient_nw_reg_hndl_t, mmclient_nw_reg_ind_cb_fn_t, mmclient_nw_reg_validity_mask_t, void*);

// MMCLIENT_NW_REG_GET_PROPERTIES
typedef mmclient_status_t (*qti_mmclient_nw_reg_get_properties)(mmclient_nw_reg_hndl_t, mmclient_nw_reg_properties_t*);

// MMCLIENT_NW_REG_REGISTER_NETWORK
typedef mmclient_status_t (*qti_mmclient_nw_reg_register_network)(mmclient_nw_reg_hndl_t, mmclient_nw_reg_register_network_info_t *);

// MMCLIENT_NW_REG_GET_OPERATOR
typedef mmclient_status_t (*qti_mmclient_nw_reg_get_operator)(mmclient_nw_reg_hndl_t, mmclient_nw_reg_properties_t*);

// MMCLIENT_NW_REG_SCAN_OPERATORS
typedef mmclient_status_t (*qti_mmclient_nw_reg_scan_operators)(mmclient_nw_reg_hndl_t, mmclient_nw_reg_properties_t*, size_t*);


// MMCLIENT_NW_REG_GET_RADIO_SETTINGS
typedef mmclient_status_t (*qti_mmclient_nw_reg_get_radio_settings)(mmclient_nw_reg_hndl_t, mmclient_nw_reg_radio_settings_t*);

// MMCLIENT_NW_REG_SET_RADIO_SETTINGS
typedef mmclient_status_t (*qti_mmclient_nw_reg_set_radio_settings)(mmclient_nw_reg_hndl_t, mmclient_nw_reg_radio_settings_t*);


// MMCLIENT_SIM_GET_SRVC_HNDL
typedef mmclient_sim_hndl_t (*qti_mmclient_sim_get_srvc_hndl)(mmclient_nad_hndl_t, mmclient_sim_cb_func_t, void*);


// MMCLIENT_SIM_RELEASE_SRVC_HNDL
typedef mmclient_status_t (*qti_mmclient_sim_release_srvc_hndl)(mmclient_sim_hndl_t);

// MMCLIENT_SIM_ENTER_PIN
typedef mmclient_status_t (*qti_mmclient_sim_enter_pin)(mmclient_sim_hndl_t, mmclient_sim_enter_pin_info_t*);

// MMCLIENT_SIM_RESET_PIN
typedef mmclient_status_t (*qti_mmclient_sim_reset_pin)(mmclient_sim_hndl_t, mmclient_sim_reset_pin_info_t*);

// MMCLIENT_SIM_SET_PIN_PROTECTION
typedef mmclient_status_t (*qti_mmclient_sim_set_pin_protection)(mmclient_sim_hndl_t, mmclient_sim_lock_pin_info_t*);

// MMCLIENT_SIM_GET_PROPERTIES
typedef mmclient_status_t (*qti_mmclient_sim_get_properties)(mmclient_sim_hndl_t, mmclient_sim_properties_t*);

// MMCLIENT_SIM_REGISTER_IND
typedef mmclient_status_t (*qti_mmclient_sim_register_ind)(mmclient_sim_hndl_t, mmclient_sim_ind_cb_fn_t, mmclient_sim_properties_validity_mask_t, void*);


#endif /* _QTI_H_ */
