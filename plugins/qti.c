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


#define PATH_NAD_0  "NAD_0"
#define PATH_NAD_1  "NAD_1"
#define PATH_NAD_2  "NAD_2"
//#define MMCLIB_PATH "libmdmmgr_client.so"
#define MMCLIB_PATH "libmdmmgr_client.so.0"

#define QTI_MMCLIENT_RETRY_S 10

#define MAX_NAD_STATUS_RETRIES 20
#define NAD_STATUS_RETRY_TIME_S 5

#define MAX_NAD_HANDLE_RETRIES 20
#define NAD_HANDLE_RETRY_TIME_S 5

static void qti_modem_exit(void);
static void qti_modem_remove(struct ofono_modem *modem);

static char* mmclient_func_name_list[] =
{
    MMCLIENT_INIT,
    MMCLIENT_GET_NUM_NAD_INSTANCES,
    MMCLIENT_GET_NAD_HANDLE,
    MMCLIENT_RELEASE_NAD_HANDLE,
    MMCLIENT_GET_NAD_STATUS,

    MMCLIENT_DATA_GET_SRVC_HNDL,
    MMCLIENT_DATA_START_CALL,
    MMCLIENT_DATA_STOP_CALL,
    MMCLIENT_DATA_GET_CALL_INFO,
    MMCLIENT_DATA_RELEASE_SRVC_HNDL,
    MMCLIENT_DATA_GET_CALL_END_REASON,
    MMCLIENT_DATA_GET_CURRENT_BEARER_TECH,

    MMCLIENT_PROFILE_QUERY,
    MMCLIENT_PROFILE_CREATE,
    MMCLIENT_PROFILE_DELETE,
    MMCLIENT_PROFILE_MODIFY,
    MMCLIENT_PROFILE_SET_INITIAL_ATTACH,

    MMCLIENT_BANDWIDTH_REGISTER_IND,
    MMCLIENT_BANDWIDTH_QUERY,

    MMCLIENT_ATTACH_GET_STATUS,
    MMCLIENT_ATTACH_SET_ATTACH,

    MMCLIENT_NW_REG_GET_SRVC_HNDL,
    MMCLIENT_NW_REG_RELEASE_SRVC_HNDL,
    MMCLIENT_NW_REG_PROPERTIES_REGISTER_IND,
    MMCLIENT_NW_REG_GET_PROPERTIES,
    MMCLIENT_NW_REG_REGISTER_NETWORK,
    MMCLIENT_NW_REG_GET_OPERATOR,
    MMCLIENT_NW_REG_SCAN_OPERATORS,
    MMCLIENT_NW_REG_GET_RADIO_SETTINGS,
    MMCLIENT_NW_REG_SET_RADIO_SETTINGS,

    MMCLIENT_SIM_GET_SRVC_HNDL,
    MMCLIENT_SIM_RELEASE_SRVC_HNDL,
    MMCLIENT_SIM_ENTER_PIN,
    MMCLIENT_SIM_RESET_PIN,
    MMCLIENT_SIM_SET_PIN_PROTECTION,
    MMCLIENT_SIM_GET_PROPERTIES,
    MMCLIENT_SIM_REGISTER_IND
};

static GHashTable* mmclient_func_name_hash;

void* get_func_mmclient(char* name)
{
    return g_hash_table_lookup(mmclient_func_name_hash, name);
}

gboolean qti_retry_method(gpointer user_data)
{
    struct qti_retry_data *retry_data = (struct qti_retry_data *)user_data;

    ofono_info("[%s]: try (%d)...", retry_data->name, *(retry_data->retries));

    if ( (*(retry_data->retries)) ++ < retry_data->maxRetries) {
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
        g_timeout_add_seconds(retry_data->timeout,
        qti_retry_method, retry_data);
        return FALSE;
    }
    retry_data->cb(QTI_SUCCESS, retry_data);
    return TRUE;
}


void qti_mmclient_sys_cb_func_t(mmclient_sys_ind_info_t *info, void* user_data)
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

    modem = (struct ofono_modem *)user_data;
    data = ofono_modem_get_data(modem);
    path = ofono_modem_get_path(modem);

    DBG("[%s]", path);

    if (info == NULL) {
        ofono_error("[%s] [%s] can not get call back information", path, __func__);
        return;
    }

    DBG("[%s] received mmclient_sys_ind_info_t update for NAD: %d", path, info->nad_inst);

    if (info->ind_type == MMCLIENT_NAD_SYS_IND_TYPE) {
        data->sys_ind = info->data.sys_ind;
        switch (data->sys_ind) {
        case  MMCLIENT_SYS_IND_OOS:
            ofono_error("[%s] [%s] system indication: Modem Manager OUT OF SERVICE", path, __func__);
            qti_modem_remove(modem);
            qti_modem_exit();
            break;
        case MMCLIENT_SYS_IND_IS:
            DBG("[%s] [%s] sys indication:Modem Manager IN SERVICE", path, __func__);
            break;
        }
    } else if (info->ind_type == MMCLIENT_NAD_STATUS_IND_TYPE) {
        data->nad_status = info->data.nad_status;
        switch (data->nad_status) {
        case MMCLIENT_NAD_OFFLINE:
            ofono_modem_set_powered(modem, FALSE);
            break;
        case MMCLIENT_NAD_ONLINE:
            ofono_modem_set_powered(modem, TRUE);
            break;
        default:
            ofono_error("[%s] [%s] invalid nad status type %d", path, __func__, data->nad_status);
            break;
        }
    } else {
        ofono_error("[%s] [%s] invalid ind_type %d", path, __func__, info->ind_type);
        return;
    }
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

    DBG("[%s] qti_modem_probe success", path);
    return 0;
}


static int qti_get_nad_handle_status(struct ofono_modem *modem, mmclient_nad_inst_t inst,
            struct qti_data *data, mmclient_sys_cb_info_t *cb_info)
{
    const char *path = ofono_modem_get_string(modem, "Path");
    mmclient_nad_hndl_t handle;
    mmclient_status_t status;
    mmclient_nad_status_t nad_status;
    DBG("[%s] %s", path, __func__);

    handle = MMCLIENT_FUNC_INVOKE(qti_mmclient_get_nad_handle,
                                  MMCLIENT_GET_NAD_HANDLE)(inst, cb_info);
    if (handle == NULL) {
        ofono_error("[%s] %s: can not get nad handle for instance: %d ", path, __func__, inst);
        return -1;
    } else {
        DBG("[%s] get nad handle %p for instance: %d", path, handle, inst);
        data->nad_inst = inst;
        data->nad_handle = handle;
    }

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_get_nad_status, MMCLIENT_GET_NAD_STATUS)(handle, &nad_status);
    if (status != MMCLIENT_SUCCESS) {
        ofono_error("[%s] Can not get status for instance: %d ", path, inst);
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

    return FALSE;
}


static int qti_modem_enable(struct ofono_modem *modem)
{
    struct qti_data *data = ofono_modem_get_data(modem);
    const char *path = ofono_modem_get_string(modem, "Path");
    int retval;
    int nad_handle_retries;

    DBG("Enable Qti Modem :[%s]", path);

    data->cb_info.cb = qti_mmclient_sys_cb_func_t;
    data->cb_info.userdata = modem;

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
        g_timeout_add_seconds(NAD_HANDLE_RETRY_TIME_S,
               qti_get_nad_handle_status_retry, modem);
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

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_release_nad_handle,
                                  MMCLIENT_RELEASE_NAD_HANDLE)(data->nad_handle);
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
    ofono_modem_set_data(modem, NULL);
    g_free(data);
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

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_get_nad_status, MMCLIENT_GET_NAD_STATUS)(
                  qti_data->nad_handle, &(qti_data->nad_status));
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
            g_free(cbd);
            return FALSE;
        }
    }
    else {
        ofono_error("[%s] %s: can not get nad status for instance: %d ", path, __func__, qti_data->nad_inst);
        CALLBACK_WITH_FAILURE(cb, cbd->data);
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
        g_timeout_add_seconds(NAD_STATUS_RETRY_TIME_S,
        qti_get_nad_status_retry, cbd);
    }
}

static void qti_modem_pre_sim(struct ofono_modem *modem)
{
    struct qti_data *data = ofono_modem_get_data(modem);
    const char *path = ofono_modem_get_path(modem);

    DBG("[%s] data->nad_handle=%p ", path, data->nad_handle);
    struct ofono_sim * ofosim = ofono_sim_create(modem, 0, QTIMODEM, data);
    data->sim = ofosim;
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

    DBG("[%s] data->nad_handle=%p ", path, data->nad_handle);

    data->netreg = ofono_netreg_create(modem, 0, QTIMODEM, data);
    gprs = ofono_gprs_create(modem, 0, QTIMODEM, data);
    gc = ofono_gprs_context_create(modem, 0, QTIMODEM, data);
    if (gc) {
        ofono_gprs_context_set_type(gc, OFONO_GPRS_CONTEXT_TYPE_INTERNET);
        ofono_gprs_add_context(gprs, gc);
    }
}


// return 0 for success
static int qti_get_mmclient_func_list(gchar *filename)
{
    int retVal = -1; // default to error
    size_t i;
    void* handle;
    void* func;

    mmclient_func_name_hash = g_hash_table_new(g_str_hash, g_str_equal);
    handle = dlopen(filename, RTLD_NOW);
    if (handle == NULL) {
        ofono_error("Can't load %s: %s", filename, dlerror());
        return retVal;
    }

    for (i = 0; i < sizeof(mmclient_func_name_list) / sizeof(char *); i ++) {
        func = dlsym(handle, mmclient_func_name_list[i]);
        if (func == NULL) {
            ofono_error("Can't load symbol: %s", dlerror());
        }
        g_hash_table_insert(mmclient_func_name_hash, mmclient_func_name_list[i], func);
    }

    return 0;
}

// return 0 for success
static int qti_mmclient_lib_init()
{
    int retVal;
    mmclient_status_t status;
    // load the handles of the mmclient functions
    ofono_info("%s: mmclient initialized: %s", __func__, MMCLIB_PATH);
    retVal = qti_get_mmclient_func_list(MMCLIB_PATH);
    if (retVal != 0) {
        ofono_error("qti_mmclient_lib_init: mmclient library loading error");
        return retVal;
    }

    // mmclient init, wait for infinite
    while (true) {
        status = MMCLIENT_FUNC_INVOKE(qti_mmclient_init, MMCLIENT_INIT)();
        if (status == MMCLIENT_FAILURE) {
            ofono_error("qti_mmclient_lib_init: mmclient init failure");
            g_usleep (QTI_MMCLIENT_RETRY_S * G_USEC_PER_SEC);
        }
        else {
            break;
        }
    }
    ofono_info("%s: mmclient initialized", __func__);

    return 0;
}

static int create_modem(const char *type, int nad)
{
    struct ofono_modem *modem;
    char dev_name[64];
    int retval;
    snprintf(dev_name, sizeof(dev_name), "NAD_%d", nad);
    modem = ofono_modem_create(dev_name, type);
    if (modem == NULL) {
        ofono_error("ofono_modem_create failed for type %s for nad: %d", type, nad);
        return -ENODEV;
    }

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

static int qti_modem_init(void)
{
    uint32_t num_nads;
    mmclient_status_t status;
    int retval;
    int nad;

    // register the driver
    retval = ofono_modem_driver_register(&qti_driver);
    if (retval != 0) {
        ofono_error("%s: ofono_modem_driver_register returned: %d", __func__, retval);
        return retval;
    }

    // init mmclient
    retval = qti_mmclient_lib_init();
    if (retval != 0) {
        ofono_error("%s: can not initialize mmclient", __func__);
        return retval;
    }

    // get number of NADs, wait for infinite
    while (true) {
        status = MMCLIENT_FUNC_INVOKE(qti_mmclient_get_num_nad_instances,
                         MMCLIENT_GET_NUM_NAD_INSTANCES)(&num_nads);
        if(status == MMCLIENT_FAILURE) {
            ofono_error("%s: Can not invoke mmclient_get_num_nad_instances", __func__);
            g_usleep (QTI_MMCLIENT_RETRY_S * G_USEC_PER_SEC);
        }
        else {
            break;
        }
    }

    ofono_info("%s: num_nads=%d", __func__, num_nads);

    // create modem
    for (nad = 0; nad < num_nads; nad ++) {
        create_modem(QTIMODEM_TYPE, nad);
    }

    return 0;
}

static void qti_modem_exit(void)
{
    ofono_modem_driver_unregister(&qti_driver);
}

OFONO_PLUGIN_DEFINE(qti, "QTI modem driver", VERSION,
    OFONO_PLUGIN_PRIORITY_DEFAULT, qti_modem_init, qti_modem_exit)
