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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <gdbus.h>
#include <ofono/log.h>
#include <ofono/modem.h>
#include <ofono/netreg.h>
#include <plugins/qti.h>

#include "ofono.h"
#include "qtimodem.h"
#include "src/common.h"

struct netreg_data {
    mmclient_nad_hndl_t nad_handle;
    mmclient_nw_reg_hndl_t reg_handle;
    struct ofono_watchlist *nw_reg_properties_watches;
    mmclient_nw_reg_properties_t nw_reg_properties;
    gboolean nw_reg_properties_valid;
    ofono_netreg_status_cb_t  netreg_status_cb;
    int current_rat;
    const char *modemPath;
};

static void nw_reg_properties_watch_cb(gpointer data, gpointer user_data)
{
    struct ofono_watchlist_item *item = data;
    struct ofono_netreg *netreg = user_data;
    struct netreg_data *netreg_data = ofono_netreg_get_data(netreg);
    if (item->notify) {
        ((qti_nw_reg_properties_change_cb) item->notify)(netreg,
            &(netreg_data->nw_reg_properties), item->notify_data);
    }
}

static void qti_mmclient_nw_reg_ind_cb_fn_t(mmclient_nw_reg_properties_t *nw_reg_properties, void * user_data)
{
    struct ofono_netreg *netreg;
    struct netreg_data *data;
    if (nw_reg_properties == NULL) {
        ofono_error("[%s] invalid nw_reg_properties callback. nw_reg_properties is NULL ",  __func__);
        return;
    }
    if (user_data == NULL) {
        ofono_error("[%s] invalid nw_reg_properties callback. user_data is NULL ",  __func__);
        return;
    }
    netreg = user_data;
    data = ofono_netreg_get_data(netreg);

    if (data == NULL) {
        ofono_info("[%s] invalid nw_reg_properties callback. network-registration data is NULL ",  __func__);
        return;
    }

    DBG("[%s] %s %p", data->modemPath, __func__, user_data);
    if (nw_reg_properties == NULL) {
        ofono_error("[%s] [%s] NULL nw_reg_properties callback ", data->modemPath, __func__);
        return;
    }
    memcpy(&(data->nw_reg_properties), nw_reg_properties, sizeof(data->nw_reg_properties));
    data->nw_reg_properties_valid = 1;
    if (data->nw_reg_properties_watches->items)
        g_slist_foreach(data->nw_reg_properties_watches->items, nw_reg_properties_watch_cb, netreg);

}

ofono_bool_t qti_mmclient_nw_reg_properties_add_watch(struct ofono_netreg *netreg, unsigned int *id,
                    qti_nw_reg_properties_change_cb cb, void *data,
                    ofono_destroy_func destroy)
{
    struct netreg_data *netreg_data = ofono_netreg_get_data(netreg);
    struct ofono_watchlist_item *item;
    unsigned int watch_id;
    DBG("[%s] %s", netreg_data->modemPath, __func__);
    if (netreg == NULL)
        return 0;
    item = g_new0(struct ofono_watchlist_item, 1);
    item->notify = cb;
    item->destroy = destroy;
    item->notify_data = data;
    watch_id = __ofono_watchlist_add_item(netreg_data->nw_reg_properties_watches, item);
    DBG("[%s] %s watch_id %d", netreg_data->modemPath, __func__, watch_id);
    if (watch_id == 0) {
        return FALSE;
    }
    *id = watch_id;
    return TRUE;
}

void qti_mmclient_nw_reg_properties_remove_watch(struct ofono_netreg *netreg, unsigned int *id)
{
    struct netreg_data *netreg_data = ofono_netreg_get_data(netreg);
    __ofono_watchlist_remove_item(netreg_data->nw_reg_properties_watches, *id);
}

static int to_ofono_tech(int technology)
{
    switch (technology) {
    case MMCLIENT_NW_REG_TECH_GSM:
        return ACCESS_TECHNOLOGY_GSM;
    case MMCLIENT_NW_REG_TECH_EDGE:
        return ACCESS_TECHNOLOGY_GSM_EGPRS;
    case MMCLIENT_NW_REG_TECH_UMTS:
        return ACCESS_TECHNOLOGY_UTRAN;
    case MMCLIENT_NW_REG_TECH_HSPA:
        return ACCESS_TECHNOLOGY_UTRAN_HSDPA_HSUPA;
    case MMCLIENT_NW_REG_TECH_LTE:
        return ACCESS_TECHNOLOGY_EUTRAN;
    }
    return -1;
}

int to_ofono_status(int status)
{
    switch (status) {
    case MMCLIENT_NW_REG_STATUS_UNREGISTERED :
        return NETWORK_REGISTRATION_STATUS_NOT_REGISTERED;
    case MMCLIENT_NW_REG_STATUS_REGISTERED:
        return NETWORK_REGISTRATION_STATUS_REGISTERED;
    case MMCLIENT_NW_REG_STATUS_ROAMING:
        return NETWORK_REGISTRATION_STATUS_ROAMING;
    case MMCLIENT_NW_REG_STATUS_SEARCHING:
        return NETWORK_REGISTRATION_STATUS_SEARCHING;
    case MMCLIENT_NW_REG_STATUS_DENIED:
        return NETWORK_REGISTRATION_STATUS_DENIED;
    case MMCLIENT_NW_REG_STATUS_UNKNOWN:
        return NETWORK_REGISTRATION_STATUS_UNKNOWN;
    }
    return -1;
}

static void qti_registration_status(struct ofono_netreg *netreg,
                ofono_netreg_status_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    mmclient_nw_reg_properties_t reg_properties;
    mmclient_status_t status;
    int nwstatus = NETWORK_REGISTRATION_STATUS_REGISTERED;
    int lac = -1;
    int ci = -1;
    int tech = ACCESS_TECHNOLOGY_EUTRAN;
    DBG("[%s] %s", data->modemPath, __func__);
    if (data->nw_reg_properties_valid) {
        if (data->nw_reg_properties.status != MMCLIENT_NW_REG_STATUS_UNKNOWN) {
            DBG("[%s] %s The earlier update from Modem Manager can be used. nw_reg_properties.status %d",
                    data->modemPath, __func__, data->nw_reg_properties.status);
            lac = data->nw_reg_properties.lac;
            ci = data->nw_reg_properties.cell_id;
            tech = to_ofono_tech(data->nw_reg_properties.technology);
            nwstatus = to_ofono_status(data->nw_reg_properties.status);
            DBG("[%s] lac %d ci %d ofono status %d ofono tech %d", data->modemPath, lac, ci, nwstatus, tech);
            CALLBACK_WITH_SUCCESS(cb, nwstatus, lac, ci, tech, user_data);
            return;
        } else {
            DBG("[%s] %s The earlier update from Modem Manager can not be used since nw_reg_properties.status is unknown", data->modemPath, __func__);
        }
    }
    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_get_operator,
                MMCLIENT_NW_REG_GET_OPERATOR)(data->reg_handle,&(reg_properties));
    if (status != MMCLIENT_SUCCESS) {
        ofono_error("[%s] %s: failed to invoke mmclient_nw_reg_get_operator", data->modemPath, __func__);
        CALLBACK_WITH_FAILURE(cb, -1, -1, -1, -1, user_data);
        return;
    }
    DBG("[%s] MMClient lac %d ci %d mm status %d mm tech %d", data->modemPath, reg_properties.lac,
                reg_properties.cell_id, reg_properties.status, reg_properties.technology);

    lac = reg_properties.lac;
    ci = reg_properties.cell_id;
    tech = to_ofono_tech(reg_properties.technology);
    nwstatus = to_ofono_status(reg_properties.status);
    DBG("[%s] lac %d ci %d ofono status %d ofono tech %d", data->modemPath, lac, ci, nwstatus, tech);
    CALLBACK_WITH_SUCCESS(cb, nwstatus, lac, ci, tech, user_data);
}

static void qti_current_operator(struct ofono_netreg *netreg, ofono_netreg_operator_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    struct ofono_network_operator *operator = g_try_new0(struct ofono_network_operator, 1);
    mmclient_nw_reg_properties_t reg_properties;
    mmclient_status_t status;
    DBG("[%s] %s", data->modemPath, __func__);
    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_get_operator,
             MMCLIENT_NW_REG_GET_OPERATOR)(data->reg_handle,&(reg_properties));
    if (status != MMCLIENT_SUCCESS) {
        ofono_error("[%s] %s: failed to invoke mmclient_nw_reg_get_operator", data->modemPath, __func__);
        CALLBACK_WITH_FAILURE(cb, NULL, user_data);
        return;
    }
    strncpy(operator->name, reg_properties.operator_name,  MMCLIENT_OPERATOR_NAME_LEN);
    strncpy(operator->mcc, reg_properties.mcc, MMCLIENT_MCC_LEN);
    strncpy(operator->mnc, reg_properties.mnc, MMCLIENT_MNC_LEN);
    DBG("[%s] MMClient lac %d ci %d mm status %d mm tech %d", data->modemPath, reg_properties.lac,
                reg_properties.cell_id, reg_properties.status, reg_properties.technology);

    operator->tech = to_ofono_tech(reg_properties.technology);
    operator->status = to_ofono_status(reg_properties.status);

    DBG("[%s] %s name: %s mcc: %s mnc: %s ofono status %d ofono tech %d",
                data->modemPath, __func__, operator->name,
                operator->mcc, operator->mnc, operator->status, operator->tech);
    CALLBACK_WITH_SUCCESS(cb, operator, user_data);
    g_free(operator);
}

#define MAX_GET_OPERATOR_RETRIES 3
#define GET_OPERATOR_RETRY_TIME_S 15


int qti_get_operator(struct ofono_netreg *netreg, char* operator_name, size_t size)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    mmclient_status_t status;
    mmclient_nw_reg_properties_t reg_properties;
    int retry;
    DBG("[%s] %s", data->modemPath, __func__);
    if ((data->nw_reg_properties_valid) && (strlen(data->nw_reg_properties.operator_name) > 0)) {
        DBG("[%s] %s retrieve operator from local cache: %s",data->modemPath, __func__, data->nw_reg_properties.operator_name);
        strncpy(operator_name, data->nw_reg_properties.operator_name, size);
        return 0;
    }

    for (retry = 0; retry < MAX_GET_OPERATOR_RETRIES; retry ++) {
        status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_get_operator,
                MMCLIENT_NW_REG_GET_OPERATOR)(data->reg_handle,&(reg_properties));
        if ((status == MMCLIENT_SUCCESS) && (strlen(reg_properties.operator_name) > 0)) {
            DBG("[%s] %s retrieve operator from MM: %s", data->modemPath, __func__, operator_name);
            strncpy(operator_name, reg_properties.operator_name, size);
            return 0;
        }
        DBG("[%s] %s failed to retrieve operator from MM: try(%d)", data->modemPath, __func__, retry);
        g_usleep (GET_OPERATOR_RETRY_TIME_S * G_USEC_PER_SEC);
    }
    operator_name[0] = '\0';
    ofono_error("[%s] %s: failed to invoke mmclient_nw_reg_get_operator", data->modemPath, __func__);
    return 0;
}


static void qti_list_operators(struct ofono_netreg *netreg,\
            ofono_netreg_operator_list_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    size_t  *num_operators;
    int i;
    mmclient_status_t status;
    mmclient_nw_reg_properties_t  *reg_properties_array;
    DBG("[%s] %s", data->modemPath, __func__);
    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_scan_operators,
                MMCLIENT_NW_REG_SCAN_OPERATORS)(data->reg_handle, reg_properties_array, num_operators);
    DBG("found %d operators", *num_operators);
    if (status == MMCLIENT_SUCCESS) {
        struct ofono_network_operator *list = g_try_new0(struct ofono_network_operator, *num_operators);
        if (!list) {
            CALLBACK_WITH_FAILURE(cb, 0, NULL, user_data);
            return;
        }

    for ( i = 0; i < *num_operators; i++) {
        strncpy(list[i].name, reg_properties_array[i].operator_name, MMCLIENT_OPERATOR_NAME_LEN);
        strncpy(list[i].mcc, reg_properties_array[i].mcc, MMCLIENT_MCC_LEN);
        strncpy(list[i].mnc, reg_properties_array[i].mnc, MMCLIENT_MNC_LEN);
        switch(reg_properties_array[i].status) {
        case  MMCLIENT_NW_REG_STATUS_ROAMING:
            list[i].status = 5;
            break;
        case  MMCLIENT_NW_REG_STATUS_SEARCHING:
            list[i].status = 2;
            break;
        case  MMCLIENT_NW_REG_STATUS_DENIED:
            list[i].status = 3;
            break;
        case MMCLIENT_NW_REG_STATUS_UNKNOWN:
            list[i].status = 4;
            break;
        case MMCLIENT_NW_REG_STATUS_REGISTERED:
            list[i].status = 1;
            break;
        default:
            list[i].status = 0;
            break;
        }

        switch( reg_properties_array[i].technology) {
        case 0: /* GSM */
            list[i].tech = ACCESS_TECHNOLOGY_GSM;
            break;
        case 1: /* EDGE */
            list[i].tech = ACCESS_TECHNOLOGY_GSM_EGPRS;
            break;
        case 2: /* UMTS */
            list[i].tech = ACCESS_TECHNOLOGY_UTRAN;
            break;
        case 3: /* HSPA */
            list[i].tech = ACCESS_TECHNOLOGY_UTRAN_HSDPA_HSUPA;
            break;
        case 4: /* LTE */
            list[i].tech = ACCESS_TECHNOLOGY_EUTRAN;
            break;
        }
        DBG("%s (%s:%s) status %d", list[i].name,
                list[i].mcc, list[i].mnc, list[i].status);
    }

    CALLBACK_WITH_SUCCESS(cb, *num_operators, list, user_data);
    g_free(list);
    } else {

        CALLBACK_WITH_FAILURE(cb, 0, NULL, user_data);
        }
    g_free(reg_properties_array);
}

static void qti_register_auto(struct ofono_netreg *netreg,
                ofono_netreg_register_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    mmclient_status_t status;
    mmclient_nw_reg_register_network_info_t  *network_info;
    DBG("[%s] %s", data->modemPath, __func__);
    network_info = g_new0(mmclient_nw_reg_register_network_info_t, 1);
    network_info->system_sel_pref = MMCLIENT_NW_REG_SEL_PREF_AUTO;
    strncpy(network_info->mcc, data->nw_reg_properties.mcc, MMCLIENT_MCC_LEN);
    strncpy(network_info->mnc, data->nw_reg_properties.mnc, MMCLIENT_MNC_LEN);
    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_register_network,
            MMCLIENT_NW_REG_REGISTER_NETWORK)(data->reg_handle, network_info);
    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, user_data);
    else
        CALLBACK_WITH_FAILURE(cb, user_data);

        g_free(network_info);
}

static void qti_register_manual(struct ofono_netreg *netreg,
                const char *mcc, const char *mnc,
                ofono_netreg_register_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    mmclient_status_t status;
    mmclient_nw_reg_register_network_info_t  *network_info;
    DBG("[%s] %s", data->modemPath, __func__);
    network_info = g_new0(mmclient_nw_reg_register_network_info_t, 1);
    network_info->system_sel_pref = MMCLIENT_NW_REG_SEL_PREF_MANUAL;
    strncpy(network_info->mcc, data->nw_reg_properties.mcc, MMCLIENT_MCC_LEN);
    strncpy(network_info->mnc, data->nw_reg_properties.mnc, MMCLIENT_MNC_LEN);

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_register_network,
                          MMCLIENT_NW_REG_REGISTER_NETWORK)(data->reg_handle, network_info);
    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, user_data);
    else
        CALLBACK_WITH_FAILURE(cb, user_data);

    g_free(network_info);
}

static int dbm_to_strength(int8_t dbm)
{
    if (dbm > -55)
        return 100;
    else if (dbm > -65)
        return 80;
    else if (dbm > -75)
        return 60;
    else if (dbm > -85)
        return 40;
    else if (dbm > -95)
        return 20;
    else if (dbm > -105)
        return 0;

    return -1;
}

static void qti_signal_strength(struct ofono_netreg *netreg,
                ofono_netreg_strength_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    mmclient_status_t status;
    int strength;
    mmclient_nw_reg_properties_t reg_properties;
    DBG("[%s] %s", data->modemPath, __func__);

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_get_operator,
                    MMCLIENT_NW_REG_GET_OPERATOR)(data->reg_handle,&reg_properties);
    if (status != MMCLIENT_SUCCESS) {
        ofono_error("[%s] %s: failed to invoke mmclient_nw_reg_get_operator",
                         data->modemPath, __func__);
        CALLBACK_WITH_FAILURE(cb, -1, user_data);
    } else {
        strength = dbm_to_strength(reg_properties.signal_strength);
        DBG("[%s] %s dbm: %d, strength: %d", data->modemPath, __func__,
                               reg_properties.signal_strength, strength);
        CALLBACK_WITH_SUCCESS(cb, strength, user_data);
    }
}

static gboolean qti_ofono_netreg_register(gpointer user)
{
    struct ofono_netreg *netreg = user;
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    DBG("[%s] %s", data->modemPath, __func__);
    ofono_netreg_register(netreg);

    return FALSE;
}
static int qti_netreg_probe(struct ofono_netreg *netreg,
                unsigned int vendor, void *user_data)
{
    struct netreg_data *data = g_new0(struct netreg_data, 1);
    mmclient_status_t status;
    struct qti_data *qti_data = user_data;

    data->nw_reg_properties_watches = __ofono_watchlist_new(g_free);
    data->nw_reg_properties_valid = 0;
    data->modemPath = ofono_modem_get_path(qti_data->modem);
    ofono_netreg_set_data(netreg, data);
    DBG("[%s] %s", data->modemPath, __func__);

    mmclient_nw_reg_validity_mask_t valid_mask =
        MMCLIENT_NW_REG_MODE_MASK
        | MMCLIENT_NW_REG_STATUS_MASK
        | MMCLIENT_NW_REG_LAC_MASK
        | MMCLIENT_NW_REG_CELL_ID_MASK
        | MMCLIENT_NW_REG_MCC_MASK
        | MMCLIENT_NW_REG_MNC_MASK
        | MMCLIENT_NW_REG_TECH_MASK
        | MMCLIENT_NW_REG_OPERATOR_NAME_MASK
        | MMCLIENT_NW_REG_SIGNAL_STRENGTH_MASK;

    data->nad_handle = qti_data->nad_handle;
    data->current_rat = MMCLIENT_NW_REG_TECH_GSM;
    if (qti_data->reg_handle != NULL) {
        data->reg_handle = qti_data->reg_handle;
        DBG("[%s] %s reg_handle: %p netreg: %p", data->modemPath, __func__, data->reg_handle, netreg);
    } else {
        data->reg_handle = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_get_srvc_hndl,
                           MMCLIENT_NW_REG_GET_SRVC_HNDL)(data->nad_handle, NULL);
        if (data->reg_handle == NULL) {
            ofono_error("[%s] %s: failed to get reg handler", data->modemPath, __func__);
            return -1;
        }
        qti_data->reg_handle = data->reg_handle;
        DBG("[%s] %s reg_handle: %p netreg: %p", data->modemPath, __func__, data->reg_handle, netreg);
    }
    DBG("[%s] %s reg_handle: %p netreg: %p", data->modemPath, __func__, data->reg_handle, netreg);
    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_properties_register_ind,
            MMCLIENT_NW_REG_PROPERTIES_REGISTER_IND)(data->reg_handle,
            qti_mmclient_nw_reg_ind_cb_fn_t, valid_mask, netreg);

    if (status == MMCLIENT_FAILURE) {
        ofono_error("[%s] %s: failed to  register properties ind", data->modemPath, __func__);
        return -1;
    }

    g_idle_add(qti_ofono_netreg_register, netreg);
    return 0;
}

static void qti_netreg_remove(struct ofono_netreg *netreg)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    mmclient_status_t status;
    DBG("[%s] %s", data->modemPath, __func__);
    ofono_netreg_set_data(netreg, NULL);
    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_release_srvc_hndl,
                                  MMCLIENT_NW_REG_RELEASE_SRVC_HNDL)(data->reg_handle);
    if (status == MMCLIENT_FAILURE)
        ofono_error("[%s] %s: Failed to release  reg handler", data->modemPath, __func__);
    g_free(data);
}

static struct ofono_netreg_driver driver = {
    .name                = QTIMODEM,
    .probe               = qti_netreg_probe,
    .remove              = qti_netreg_remove,
    .registration_status = qti_registration_status,
    .current_operator    = qti_current_operator,
    .list_operators      = qti_list_operators,
    .register_auto       = qti_register_auto,
    .register_manual     = qti_register_manual,
    .strength            = qti_signal_strength,
};

void qti_netreg_init(void)
{
    ofono_netreg_driver_register(&driver);
}

void qti_netreg_exit(void)
{
    ofono_netreg_driver_unregister(&driver);
}
