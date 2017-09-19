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

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <dlfcn.h>
#include <glib.h>
#include <string.h>


#define OFONO_API_SUBJECT_TO_CHANGE
#include <ofono/plugin.h>
#include <ofono/modem.h>
#include <ofono/devinfo.h>
#include <ofono/netreg.h>
#include <ofono/sim.h>
#include <ofono/stk.h>
#include <ofono/gprs.h>
#include <ofono/gprs-context.h>
#include <ofono/radio-settings.h>
#include <ofono/log.h>
#include "qti.h"
#include <drivers/qtimodem/qtimodem.h>


#define PATH_NAD_0  "NAD0"
#define PATH_NAD_1  "NAD1"
#define PATH_NAD_2  "NAD2"

static int mmclient_init_retries;
static uint32_t num_nads = 0;
static GHashTable *g_modems = NULL;
static mmclient_sys_cb_info_t *sys_cb_info = NULL;
static guint qti_sys_cb_src_id = 0;
static guint qti_src_id = 0;
static GSList* retry_data_list = NULL;
static GRecMutex lock;
static GHashTable* hash_qti;
static gboolean get_num_of_nads_in_progress = FALSE;

#define MAX_NAD_STATUS_RETRIES      20
#define NAD_STATUS_RETRY_TIME_S     10
#define MAX_NAD_HANDLE_RETRIES      20
#define NAD_HANDLE_RETRY_TIME_S     10
#define MAX_INTERNET_CONTEXT_COUNT  10
#define MAX_IMS_CONTEXT_COUNT       1
#define MAX_MMS_CONTEXT_COUNT       0
#define MAX_WAP_CONTEXT_COUNT       0
#define MAX_QTI_MMCLIENT_RETRIES    -1
#define QTI_MMCLIENT_RETRY_TIME_S   10
#define MAX_QTI_MODEMS              3

static void qti_modem_exit(void);
static void qti_modem_remove(struct ofono_modem *modem);
static int create_modem(const char *type, int nad);

static gboolean qti_mmclient_init_cb(int result, gpointer user_data);
static gboolean qti_mmclient_init(gpointer user_data);
static gboolean qti_mmclient_get_num_nad_instances_cb(int result, gpointer user_data);
static gboolean qti_mmclient_get_num_nad_instances(gpointer user_data);
static gboolean qti_get_num_nad_instances(gpointer user_data);

struct qti_mmclient_sys_cb_data
{
    mmclient_sys_ind_info_t info;
};

GSList *qti_retry_data_list_append(const char* modem_path,
        GSList *retry_data_list, struct qti_retry_data* retry_data)
{
    DBG("[%s] %s: add retry_data %p to list ", modem_path, __func__, retry_data);
    return g_slist_append(retry_data_list, retry_data);
}

extern GSList *qti_retry_data_list_remove(const char* modem_path,
        GSList *retry_data_list, struct qti_retry_data* retry_data)

{
    GSList *list = NULL;
    DBG("[%s] %s: retry source id %d", modem_path, retry_data->name, retry_data->retry_src_id);
    if (retry_data->retry_src_id > 0) {
        g_source_remove(retry_data->retry_src_id);
    }

    list = g_slist_remove(retry_data_list, retry_data);
    DBG("[%s] %s: remove retry_data %p from list ", modem_path, __func__, retry_data);
    g_free(retry_data);
    return list;
}

gboolean qti_retry_method(gpointer user_data)
{
    struct qti_retry_data *retry_data = (struct qti_retry_data *)user_data;

    ofono_info("[%s]: try (%d)...", retry_data->name, *(retry_data->retries));

    if ( (retry_data->maxRetries < 0) ||
            ((*(retry_data->retries)) ++ < retry_data->maxRetries)) {
        if (retry_data->func(retry_data->data) == FALSE) {
            DBG("[%s]: need to retry", retry_data->name);
            return TRUE;
        }
        else {
            DBG("[%s]: success", retry_data->name);
            retry_data->cb(QTI_SUCCESS, user_data);
            return FALSE;
        }
    }
    else {
        ofono_error("[%s]: failed", retry_data->name);
        retry_data->cb(QTI_FAILURE, user_data);
        return FALSE;
    }
}

gboolean qti_retry_method_invoke(struct qti_retry_data* retry_data)
{
    *(retry_data->retries) = 0;

    if (retry_data->func(retry_data->data) == FALSE) {
        retry_data->retry_src_id = g_timeout_add_seconds(retry_data->timeout,
                    qti_retry_method, retry_data);
        DBG("[%s] %s: retry source id %d", retry_data->name, __func__, retry_data->retry_src_id);
        return FALSE;
    }
    retry_data->cb(QTI_SUCCESS, retry_data);
    return TRUE;
}

static void qti_mmclient_nad_cb_func_t(mmclient_nad_ind_info_t *info, void* user_data)
{
    struct ofono_modem *modem;
    struct qti_data *data;
    const char *path;

    if (info == NULL) {
        ofono_error("[%s] invalid mmclient_sys_cb callback. mmclient_sys_ind_info_t is NULL ",  __func__);
        return;
    }

    if (user_data == NULL) {
        ofono_error("[%s]  invalid mmclient_sys_cb callback. user_data is NULL ",  __func__);
        return;
    }

    data = (struct qti_data *)user_data;

    g_rec_mutex_lock(&lock);
    DBG("qti locked");

    modem = g_hash_table_lookup(hash_qti, data);
    if (modem == NULL) {
        DBG("Can not find the qti: %p", data);
        goto finish;
    }

    path = ofono_modem_get_path(modem);

    DBG("[%s] received mmclient_nad_ind_info_t update for NAD: %d, status: %d", path,
                info->nad_inst, info->nad_status);

    data->nad_status = info->nad_status;
    switch (data->nad_status) {
    case MMCLIENT_NAD_OFFLINE:
        DBG("[%s] power off", path);
        ofono_modem_set_powered(modem, FALSE);
        break;

    case MMCLIENT_NAD_ONLINE:
        DBG("[%s] power on", path);
        ofono_modem_set_powered(modem, TRUE);
        break;

    default:
        ofono_error("[%s] [%s] invalid nad status type %d", path, __func__, data->nad_status);
        break;
    }


finish:
    g_rec_mutex_unlock(&lock);
    DBG("qti unlocked");
}

static int from_nad_inst_to_nad_id(mmclient_nad_inst_t inst)
{
    switch (inst) {
    case MMCLIENT_NAD_INSTANCE_0:
        return 0;

    case MMCLIENT_NAD_INSTANCE_1:
        return 1;

    case MMCLIENT_NAD_INSTANCE_2:
        return 2;

    default:
        return -1;
    }
}

static gboolean qti_mmclient_sys_cb_func_t_delay(gpointer user_data)
{
    struct qti_mmclient_sys_cb_data *cb_data =( struct qti_mmclient_sys_cb_data *)user_data;
    GSList *l = NULL;
    struct ofono_modem *modem = NULL;
    int nad;

    if (cb_data->info.ind_type == MMCLIENT_IND_TYPE_SERVER) {

        ofono_info("[%s] server status: %d", __func__, cb_data->info.data.server_status);
        if (cb_data->info.data.server_status == MMCLIENT_SERVER_READY) {

            DBG("[%s] server ready. qti_get_num_nad_instances", __func__);
            qti_get_num_nad_instances(&num_nads);
        }
        else if (cb_data->info.data.server_status == MMCLIENT_SERVER_DOWN) {

            DBG("[%s] server shutdown. remove all modems", __func__);
            g_hash_table_remove_all(g_modems);
            num_nads = 0;
        }
    }
    else if (cb_data->info.ind_type == MMCLIENT_IND_TYPE_SYSTEM) {

        ofono_info("[%s] system status: %d", __func__,
                cb_data->info.data.system_status.nad_inst, cb_data->info.data.system_status.sys_ind);

        nad = from_nad_inst_to_nad_id(cb_data->info.data.system_status.nad_inst);
        DBG("[%s] nad=%d", __func__, nad);
        if (nad < 0)
        {
            ofono_error("%s invalid nad instance: %s", __func__, cb_data->info.data.system_status.nad_inst);
            goto finish;
        }

        if (cb_data->info.data.system_status.sys_ind == MMCLIENT_SYS_IND_IS) {
            // create the modem
            ofono_info("[%s] system in service. create modem %d", __func__, nad);
            create_modem(QTIMODEM_TYPE, nad);
        }
        else if (cb_data->info.data.system_status.sys_ind == MMCLIENT_SYS_IND_OOS) {
            ofono_info("[%s] system out service. remove modem %d", __func__, nad);
            g_hash_table_remove(g_modems, GINT_TO_POINTER(nad));
        }
    }

finish:
    qti_sys_cb_src_id = 0;
    g_free(cb_data);

    return FALSE;
}

static void qti_mmclient_sys_cb_func_t(mmclient_sys_ind_info_t *info, void* user_data)
{
    struct qti_mmclient_sys_cb_data *cb_data = NULL;

    if (info == NULL) {
        ofono_error("[%s] invalid mmclient_sys_cb callback. mmclient_sys_ind_info_t is NULL ",  __func__);
        return;
    }

    DBG("[%s] ind type (%d)", __func__, info->ind_type);

    cb_data = g_new0(struct qti_mmclient_sys_cb_data, 1);
    if (cb_data == NULL) {
        ofono_error("%s: failed to allocate memory", __func__);
        return;
    }

    memcpy(&(cb_data->info), info, sizeof(cb_data->info));
    qti_sys_cb_src_id = g_idle_add(qti_mmclient_sys_cb_func_t_delay, cb_data);
}

static int qti_modem_probe(struct ofono_modem *modem)
{
    struct qti_data *data;
    const char *path = ofono_modem_get_path(modem);
    DBG("Probe Qti modem: [%s]", path);
    data = g_try_new0(struct qti_data, 1);
    if (!data) {
        ofono_error("[%s] qti_modem_probe fails", path);
        return -ENOMEM;
    }
    data->reg_handle = NULL;
    data->modem = modem;
    ofono_modem_set_data(modem, data);

    g_rec_mutex_lock(&lock);
    DBG("qti locked");
    g_hash_table_insert(hash_qti, data, modem);
    DBG("Added qti %p", data);
    g_rec_mutex_unlock(&lock);
    DBG("qti unlocked");

    DBG("[%s] qti_modem_probe success", path);
    return 0;
}

static int qti_get_nad_handle_status(struct ofono_modem *modem, mmclient_nad_inst_t inst,
            struct qti_data *data, mmclient_nad_cb_info_t *cb_info)
{
    const char *path = ofono_modem_get_string(modem, "Path");
    mmclient_nad_hndl_t handle;
    mmclient_status_t status;
    mmclient_nad_status_t nad_status;
    DBG("[%s] %s", path, __func__);

    if (data->nad_handle == NULL) {
        handle = mmclient_get_nad_handle(inst, cb_info, &status);
        if (handle == NULL || status != MMCLIENT_SUCCESS) {
            ofono_error("[%s] %s: can not get nad handle for instance: %d ", path, __func__, inst);
            return -1;
        }
        else {
            DBG("[%s] get nad handle %s for instance: %d", path, handle, inst);
            data->nad_inst = inst;
            data->nad_handle = handle;
        }
    }

    status = mmclient_get_nad_status(data->nad_handle, &nad_status);
    if (status != MMCLIENT_SUCCESS) {
        ofono_error("[%s] Can not get status for instance: %d, nad_handle: %s", path, inst, data->nad_handle);
        return -1;
    }

    DBG("[%s] get status: %d for instance: %d ", path, nad_status, inst);
    data->nad_status = nad_status;
    switch (nad_status) {
    case  MMCLIENT_NAD_OFFLINE:
        ofono_modem_set_powered(modem, FALSE);
        break;

    case MMCLIENT_NAD_ONLINE:
        ofono_modem_set_powered(modem, TRUE);
        break;

    default:
        break;
    }
    return 0;
}

static gboolean qti_get_nad_handle_status_retry(gpointer user_data)
{
    struct ofono_modem *modem = (struct ofono_modem *) user_data;
    struct qti_data *data = ofono_modem_get_data(modem);
    const char *path = ofono_modem_get_string(modem, "Path");
    int retval;

    ofono_info("[%s] Trying to get nad handler(%d)...", path, data->nad_handle_retries);

    if (data->nad_handle_retries++ < MAX_NAD_HANDLE_RETRIES) {
        retval = qti_get_nad_handle_status(modem, data->nad_inst, data, &(data->cb_info));
        if (retval < 0) {
            return TRUE;
        }
        else {
            DBG("[%s] set powered on", path);
            ofono_modem_set_powered(modem, TRUE);
        }
    } else {
        ofono_error("[%s] %s: can not get nad handle for instance: %d ", path, __func__, data->nad_inst);
    }

    data->nad_handle_status_src_id = 0;
    return FALSE;
}

static int qti_modem_enable(struct ofono_modem *modem)
{
    struct qti_data *data = ofono_modem_get_data(modem);
    const char *path = ofono_modem_get_string(modem, "Path");
    int retval;
    int nad_handle_retries;

    DBG("Enable Qti Modem :[%s]", path);

    data->cb_info.cb = qti_mmclient_nad_cb_func_t;
    data->cb_info.userdata = data;

    if (g_strcmp0(PATH_NAD_0, path) == 0) {
        data->nad_inst = MMCLIENT_NAD_INSTANCE_0;
    } else if (g_strcmp0(PATH_NAD_1, path) == 0) {
        data->nad_inst = MMCLIENT_NAD_INSTANCE_1;
    } else if (g_strcmp0(PATH_NAD_2, path) == 0) {
        data->nad_inst = MMCLIENT_NAD_INSTANCE_2;
    } else {
        ofono_error("qti_modem_enable: Invalid path(%s). Can not find NAD instance", path);
        return -1;
    }
    DBG("[%s] instance %d", path, data->nad_inst);

    retval = qti_get_nad_handle_status(modem, data->nad_inst, data, &(data->cb_info));
    if (retval < 0) {
        data->nad_handle_status_src_id = g_timeout_add_seconds(NAD_HANDLE_RETRY_TIME_S,
               qti_get_nad_handle_status_retry, modem);
        DBG("Enable Qti Modem :[%s] nad_handle_status_src_id: %d",
                    path, data->nad_handle_status_src_id);
        return -EINPROGRESS;
    }
    return 0;
}

static int qti_modem_disable(struct ofono_modem *modem)
{
    const char *path = ofono_modem_get_path(modem);
    struct qti_data *data = ofono_modem_get_data(modem);
    mmclient_status_t status;

    DBG("Disable Qti Modem : [%s]", path);

    status = mmclient_release_nad_handle(data->nad_handle);
    if (status == MMCLIENT_FAILURE) {
        ofono_error("[%s] qti_modem_disable: failed to release NAD handle" , path);
        return -EINPROGRESS;
    }
    data->nad_handle = NULL;
    return 0;
}

static void qti_modem_remove(struct ofono_modem *modem)
{
    const char *path = ofono_modem_get_path(modem);
    struct qti_data *data = ofono_modem_get_data(modem);
    DBG("Remove Qti Modem : [%s]", path);

    g_rec_mutex_lock(&lock);
    DBG("qti locked");

    g_hash_table_remove(hash_qti, data);
    DBG("removed qti: %p", data);

    DBG("nad_status_src_id: %d", data->nad_status_src_id);
    if (data->nad_status_src_id > 0) {
        g_source_remove(data->nad_status_src_id);
    }
    DBG("nad_handle_status_src_id: %d", data->nad_handle_status_src_id);
    if (data->nad_handle_status_src_id > 0) {
        g_source_remove(data->nad_handle_status_src_id);
    }

    ofono_modem_set_data(modem, NULL);
    g_free(data);


    g_rec_mutex_unlock(&lock);
    DBG("qti unlocked");
}

static void qti_process_nad_status(struct cb_data *cbd)
{
    struct ofono_modem *modem = cbd->user;
    const char *path = ofono_modem_get_path(modem);
    struct qti_data *qti_data = ofono_modem_get_data(modem);
    ofono_modem_online_cb_t cb = cbd->cb;

    DBG("[%s] current NAD status : %d, ofono_online: %d", path, qti_data->nad_status, qti_data->ofono_online);

    if (qti_data->ofono_online) {
        // plan to set online
        if (qti_data->nad_status == MMCLIENT_NAD_ONLINE) {
            DBG("[%s] current MODEM status is online", path);
            CALLBACK_WITH_SUCCESS(cb, cbd->data);
        } else {
            ofono_info("[%s] qti_modem_set_online: current MODEM status is not online", path);
            CALLBACK_WITH_FAILURE(cb, cbd->data);
        }
    } else {
        // plan to set offline
        if (qti_data->nad_status == MMCLIENT_NAD_OFFLINE) {
            DBG("[%s] current MODEM status is offline", path);
            CALLBACK_WITH_SUCCESS(cb, cbd->data);
        } else {
            ofono_info("[%s] qti_modem_set_online: current MODEM status is not offline", path);
            CALLBACK_WITH_FAILURE(cb, cbd->data);
        }
    }
}

static mmclient_status_t qti_get_nad_status(struct ofono_modem *modem)
{
    const char *path = ofono_modem_get_path(modem);
    struct qti_data *qti_data = ofono_modem_get_data(modem);
    mmclient_status_t status;

    status = mmclient_get_nad_status(qti_data->nad_handle, &(qti_data->nad_status));
    if (status == MMCLIENT_SUCCESS) {
        DBG("[%s] successfully mmclient_get_nad_status. status: %d", path, qti_data->nad_status);
    }
    else {
        DBG("[%s] failed to invoke mmclient_get_nad_status. ", path);
    }

    return status;
}


static gboolean qti_get_nad_status_retry(gpointer user_data)
{
    struct cb_data *cbd = (struct cb_data *)user_data;
    struct ofono_modem *modem = cbd->user;
    struct qti_data *qti_data = ofono_modem_get_data(modem);
    const char *path = ofono_modem_get_string(modem, "Path");
    ofono_modem_online_cb_t cb = cbd->cb;

    DBG("[%s] trying to get nad status: retry(%d)", path, qti_data->nad_status_retries);

    if (qti_data->nad_status_retries ++ < MAX_NAD_STATUS_RETRIES) {
        if (qti_get_nad_status(modem) == MMCLIENT_FAILURE) {
            return TRUE;
        }
        else {
            qti_process_nad_status(cbd);
            qti_data->nad_status_src_id = 0;
            g_free(cbd);
            return FALSE;
        }
    }
    else {
        ofono_error("[%s] %s: can not get nad status for instance: %d ", path, __func__, qti_data->nad_inst);
        CALLBACK_WITH_FAILURE(cb, cbd->data);
        qti_data->nad_status_src_id = 0;
        g_free(cbd);
        return FALSE;
    }
 }

static void qti_modem_set_online(struct ofono_modem *modem, ofono_bool_t online,
                ofono_modem_online_cb_t cb, void *user_data)
{
    const char *path = ofono_modem_get_path(modem);
    struct qti_data *data = ofono_modem_get_data(modem);
    mmclient_status_t status;
    struct cb_data *cbd = cb_data_new(cb, user_data);
    cbd->user = modem;

    DBG("[%s] data->nad_handle=%p", path, data->nad_handle);
    DBG("[%s] online: %d", path, online);
    data->ofono_online = online;

    status = qti_get_nad_status(modem);
    if (status == MMCLIENT_SUCCESS) {
        qti_process_nad_status(cbd);
        g_free(cbd);
    }
    else {
        data->nad_status_src_id = g_timeout_add_seconds(NAD_STATUS_RETRY_TIME_S,
                        qti_get_nad_status_retry, cbd);
        DBG("[%s] nad_status_src_id: %d", path, data->nad_status_src_id);
    }
}

static void qti_modem_pre_sim(struct ofono_modem *modem)
{
    struct qti_data *data = ofono_modem_get_data(modem);
    const char *path = ofono_modem_get_path(modem);

    DBG("[%s] data->nad_handle=%p ", path, data->nad_handle);
    ofono_sim_create(modem, 0, QTIMODEM, data);
}

static void qti_modem_post_sim(struct ofono_modem *modem)
{
    const char *path = ofono_modem_get_path(modem);
    struct qti_data *data = ofono_modem_get_data(modem);

    DBG("[%s] data->nad_handle=%p ", path, data->nad_handle);
    ofono_radio_settings_create(modem, 0, QTIMODEM, data);
}

static void qti_modem_post_online(struct ofono_modem *modem)
{
    struct qti_data *data = ofono_modem_get_data(modem);
    struct ofono_gprs *gprs;
    struct ofono_gprs_context *gc;
    const char *path = ofono_modem_get_path(modem);
    int i, vendor;

    DBG("[%s] data->nad_handle=%p ", path, data->nad_handle);

    ofono_netreg_create(modem, 0, QTIMODEM, data);
    gprs = ofono_gprs_create(modem, 0, QTIMODEM, data);
    vendor = 0;

    for (i = 0; i < MAX_INTERNET_CONTEXT_COUNT; i++) {
        gc = ofono_gprs_context_create(modem, vendor ++, QTIMODEM, data);
        if (gc) {
            ofono_gprs_context_set_type(gc, OFONO_GPRS_CONTEXT_TYPE_INTERNET);
            ofono_gprs_add_context(gprs, gc);
        }
    }
    // create ims type context
    for (i = 0; i < MAX_IMS_CONTEXT_COUNT; i++) {
        gc = ofono_gprs_context_create(modem, vendor ++, QTIMODEM, data);
        if (gc) {
            ofono_gprs_context_set_type(gc, OFONO_GPRS_CONTEXT_TYPE_IMS);
            ofono_gprs_add_context(gprs, gc);
        }
    }
    // create mms type context
    for (i = 0; i < MAX_MMS_CONTEXT_COUNT; i++) {
        gc = ofono_gprs_context_create(modem, vendor ++, QTIMODEM, data);
        if (gc) {
            ofono_gprs_context_set_type(gc, OFONO_GPRS_CONTEXT_TYPE_MMS);
            ofono_gprs_add_context(gprs, gc);
        }
    }
    // create wap type context
    for (i = 0; i < MAX_WAP_CONTEXT_COUNT; i++) {
        gc = ofono_gprs_context_create(modem, vendor ++, QTIMODEM, data);
        if (gc) {
            ofono_gprs_context_set_type(gc, OFONO_GPRS_CONTEXT_TYPE_WAP);
            ofono_gprs_add_context(gprs, gc);
        }
    }
}

static int create_modem(const char *type, int nad)
{
    struct ofono_modem *modem;
    char dev_name[64];
    int retval;
    snprintf(dev_name, sizeof(dev_name), "NAD%d", nad);
    modem = ofono_modem_create(dev_name, type);
    if (modem == NULL) {
        ofono_error("ofono_modem_create failed for type %s for nad: %d", type, nad);
        return -ENODEV;
    }

    g_hash_table_insert(g_modems, GINT_TO_POINTER(nad), modem);

    ofono_modem_set_string(modem, "Path", dev_name);
    ofono_modem_set_integer(modem, "Registered", 0);
    ofono_modem_set_boolean(modem, "AlwaysOnline", TRUE);

    // This causes driver->probe() to be called...
    retval = ofono_modem_register(modem);
    if (retval != 0) {
        ofono_error("%s: ofono_modem_register returned: %d",
                __func__, retval);
        return retval;
    }
    return 0;
}

static gboolean qti_get_num_nad_instances(gpointer user_data)
{
    struct qti_retry_data *init_retry_data;

    DBG("%s in progress: %d", __func__,  get_num_of_nads_in_progress);
    if (get_num_of_nads_in_progress == TRUE) {
        DBG("%s in progress: %d. skip", __func__,  get_num_of_nads_in_progress);
        return FALSE;
    }
    get_num_of_nads_in_progress = TRUE;
    DBG("get_num_of_nads_in_progress changed to %d", get_num_of_nads_in_progress);

    init_retry_data = g_try_new0(struct qti_retry_data, 1);

    init_retry_data->retries = &(mmclient_init_retries);
    init_retry_data->maxRetries = MAX_QTI_MMCLIENT_RETRIES;
    init_retry_data->timeout = QTI_MMCLIENT_RETRY_TIME_S;
    init_retry_data->cb = qti_mmclient_get_num_nad_instances_cb;
    init_retry_data->func = qti_mmclient_get_num_nad_instances;
    init_retry_data->data = user_data;
    snprintf(init_retry_data->name, sizeof(init_retry_data->name), "get number of NAD instances");

    retry_data_list = qti_retry_data_list_append(QTIMODEM_TYPE,
                        retry_data_list, init_retry_data);
    qti_retry_method_invoke(init_retry_data);

    return FALSE;
}

static gboolean qti_mmclient_get_num_nad_instances_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    mmclient_status_t status;
    mmclient_nad_hndl_t handle;
    mmclient_nad_cb_info_t cb_info;
    uint32_t num_of_modems = *((uint32_t *)(retry_data->data));
    uint32_t nad;
    uint8_t cnt = 0;

    memset(&cb_info, 0, sizeof(cb_info));
    cb_info.cb = NULL;
    if (result == QTI_SUCCESS) {
        // success. need to create modems
        ofono_info("%s: num_nads=%d", __func__, (num_of_modems));

        // create modem
        for (nad = 0; nad < MAX_QTI_MODEMS; nad ++) {
            /* cb_info can't be null but cb_info.cb can be null */
            handle = mmclient_get_nad_handle(nad, &cb_info, &status);
            /* we don't care about the handle is NULL or not, just need to check if that nad is available or not */
            if(status != MMCLIENT_NAD_UNAVAILABLE) {
                cnt ++;
            } else {
                ofono_info("%s: nads=%d is unavailable, skip to next nad", __func__, nad);
                continue;
            }
            if(handle != NULL) {
                ofono_info("%s: nads=%d release nad handle %d", __func__, nad);
                if(mmclient_release_nad_handle(handle) != MMCLIENT_SUCCESS) {
                    ofono_error("%s: mmclient_release_nad_handle nads=%d fails", __func__, nad);
                    continue;
                }
            }
            create_modem(QTIMODEM_TYPE, nad);
            if(cnt == num_of_modems) {
                break;
            }
        }
    }
    else {
        // infinity retry
        ofono_error("%s: mmclient get_num_nad_instances fails. Should not be here", __func__);
    }
    retry_data->retry_src_id = 0;
    retry_data_list = qti_retry_data_list_remove(QTIMODEM_TYPE, retry_data_list, retry_data);

    get_num_of_nads_in_progress = FALSE;
    DBG("get_num_of_nads_in_progress changed to %d", get_num_of_nads_in_progress);
}


static gboolean qti_mmclient_get_num_nad_instances(gpointer user_data)
{
    uint32_t *num_nads = (uint32_t *)user_data;
    mmclient_status_t status;
    status = mmclient_get_num_nad_instances(num_nads);

    DBG("%s: mmclient_get_num_nad_instances: %d", __func__, status);
    if (status == MMCLIENT_FAILURE) {
        return FALSE;
    }
    else {
        return TRUE;
    }
}

static gboolean qti_mmclient_lib_init(gpointer user_data)
{
    struct qti_retry_data *init_retry_data;

    init_retry_data = g_try_new0(struct qti_retry_data, 1);

    init_retry_data->retries = &(mmclient_init_retries);
    init_retry_data->maxRetries = MAX_QTI_MMCLIENT_RETRIES;
    init_retry_data->timeout = QTI_MMCLIENT_RETRY_TIME_S;
    init_retry_data->cb = qti_mmclient_init_cb;
    init_retry_data->func = qti_mmclient_init;
    init_retry_data->data = user_data;
    snprintf(init_retry_data->name, sizeof(init_retry_data->name), "trying to init mmclient");

    retry_data_list = qti_retry_data_list_append(QTIMODEM_TYPE,
                        retry_data_list, init_retry_data);
    qti_retry_method_invoke(init_retry_data);

    return FALSE;
}


static gboolean qti_mmclient_init_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;

    if (result == QTI_SUCCESS) {
        // success.
        ofono_info("%s: mmclient initialized", __func__);
        qti_get_num_nad_instances(&num_nads);
    }
    else {
        // infinity retry
        ofono_error("%s: mmclient initialization fails. Should not be here", __func__);
    }
    qti_src_id = 0;
    retry_data->retry_src_id = 0;
    retry_data_list = qti_retry_data_list_remove(QTIMODEM_TYPE, retry_data_list, retry_data);
}

static gboolean qti_mmclient_init(gpointer user_data)
{
    mmclient_status_t status;
    mmclient_sys_cb_info_t *cb_info = (mmclient_sys_cb_info_t *)user_data;
    status = mmclient_init(cb_info);

    DBG("%s: mmclient_init: %d", __func__, status);
    if (status == MMCLIENT_FAILURE) {
        return FALSE;
    }
    else {
        return TRUE;
    }
}

static struct ofono_modem_driver qti_driver =
{
    .name        = QTIMODEM_TYPE,
    .probe       = qti_modem_probe,
    .remove      = qti_modem_remove,
    .enable      = qti_modem_enable,
    .disable     = qti_modem_disable,
    .set_online  = qti_modem_set_online,
    .pre_sim     = qti_modem_pre_sim,
    .post_sim    = qti_modem_post_sim,
    .post_online = qti_modem_post_online,
};

static void free_modem(gpointer data)
{
    struct ofono_modem *modem = data;
    ofono_modem_remove(modem);
}

static int qti_modem_init(void)
{
    int retval;

    ofono_info("qti modem 1.04");

    // register the driver
    retval = ofono_modem_driver_register(&qti_driver);
    if (retval != 0) {
        ofono_error("%s: ofono_modem_driver_register returned: %d", __func__, retval);
        return retval;
    }

    g_modems = g_hash_table_new_full(g_direct_hash, g_direct_equal,
                        NULL, free_modem);
    sys_cb_info = g_try_new0(mmclient_sys_cb_info_t, 1);

    sys_cb_info->cb = qti_mmclient_sys_cb_func_t;
    sys_cb_info->userdata = NULL;

    qti_sys_cb_src_id = 0;
    hash_qti = g_hash_table_new(g_direct_hash, g_direct_equal);

    // init mmclient
    qti_src_id = g_idle_add(qti_mmclient_lib_init, sys_cb_info);
    DBG("qti_src_id: %d", qti_src_id);

    return 0;
}

static void qti_modem_exit(void)
{
    g_free(sys_cb_info);
    g_hash_table_destroy(g_modems);
    g_hash_table_destroy(hash_qti);
    ofono_modem_driver_unregister(&qti_driver);

    DBG("qti_sys_cb_src_id: %d", qti_sys_cb_src_id);
    if (qti_sys_cb_src_id > 0) {
        g_source_remove(qti_sys_cb_src_id);
    }
    DBG("qti_src_id: %d", qti_src_id);
    if (qti_src_id > 0) {
        g_source_remove(qti_src_id);
    }
    while (retry_data_list != NULL) {
        struct qti_retry_data* retry_data = (struct qti_retry_data*)retry_data_list->data;
        retry_data_list = qti_retry_data_list_remove(QTIMODEM_TYPE, retry_data_list,  retry_data);
    }
}

OFONO_PLUGIN_DEFINE(qti, "QTI modem driver", VERSION,
    OFONO_PLUGIN_PRIORITY_DEFAULT, qti_modem_init, qti_modem_exit)
