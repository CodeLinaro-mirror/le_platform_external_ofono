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
#include <multimodule-mgr-oss/mmclient.h>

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

    int nad_handle_retries;
    int nad_status_retries;
    mmclient_nad_cb_info_t cb_info;
    ofono_bool_t ofono_online;

    guint nad_status_src_id;
    guint nad_handle_status_src_id;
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

    guint retry_src_id;
};

extern GSList *qti_retry_data_list_append(const char* modem_path,
        GSList *retry_data_list, struct qti_retry_data* retry_data);
extern GSList *qti_retry_data_list_remove(const char* modem_path,
        GSList *retry_data_list, struct qti_retry_data* retry_data);
extern gboolean qti_retry_method(gpointer data);
extern gboolean qti_retry_method_invoke(struct qti_retry_data* retry_data);

typedef void (*qti_nw_reg_status_change_cb)(struct ofono_netreg *netreg,
                int status, void *data);

extern ofono_bool_t qti_nw_reg_status_add_watch(struct ofono_netreg *netreg, unsigned int *id,
                    qti_nw_reg_status_change_cb cb, void *data,
                    ofono_destroy_func destroy);

extern void qti_nw_reg_status_remove_watch(struct ofono_netreg *netreg, unsigned int *id);

#endif /* _QTI_H_ */
