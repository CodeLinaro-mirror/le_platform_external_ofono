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

#define MAX_GET_NW_REG_PROPERTIES_RETRIES 5
#define GET_NW_REG_PROPERTIES_RETRY_TIME_S 10

struct netreg_info
{
    int nwstatus;
    int tech;
    int lac;
    int ci;
    int strength;
    char mcc[MMCLIENT_MCC_LEN + 1];
    char mnc[MMCLIENT_MNC_LEN + 1];
    char operator_name[MMCLIENT_OPERATOR_NAME_LEN + 1];

    mmclient_nw_reg_validity_mask_t validity_mask;
};

struct netreg_data {
    mmclient_nw_reg_hndl_t reg_handle;
    struct ofono_watchlist *nw_reg_status_watches;
    struct netreg_info netreg_info;
    const char *modemPath;

    guint netreg_register_src_id;
    guint nw_status_update_src_id;
    guint nw_signal_strength_update_src_id;

    int nw_reg_get_properties_retries;

    GSList* retry_data_list;
};

static GRecMutex lock;
static GHashTable* hash_netreg;

static void init_netreg_info(struct netreg_info* data)
{
    data->validity_mask = 0;
    data->tech = -1;
    data->lac = -1;
    data->ci = -1;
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

static int to_ofono_status(int status)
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

ofono_bool_t qti_nw_reg_status_add_watch(struct ofono_netreg *netreg, unsigned int *id,
                    qti_nw_reg_status_change_cb cb, void *data,
                    ofono_destroy_func destroy)
{
    struct netreg_data *netreg_data = ofono_netreg_get_data(netreg);
    struct ofono_watchlist_item *item;
    unsigned int watch_id;
    DBG("[%s] %s", netreg_data->modemPath, __func__);
    if (netreg == NULL)
        return 0;
    item = g_new0(struct ofono_watchlist_item, 1);
    if (item == NULL)
        return FALSE;

    item->notify = cb;
    item->destroy = destroy;
    item->notify_data = data;
    watch_id = __ofono_watchlist_add_item(netreg_data->nw_reg_status_watches, item);
    DBG("[%s] %s watch_id %d", netreg_data->modemPath, __func__, watch_id);
    if (watch_id == 0)
        return FALSE;

    if (id == NULL)
        return FALSE;
    else
        *id = watch_id;

    return TRUE;
}

void qti_nw_reg_status_remove_watch(struct ofono_netreg *netreg, unsigned int *id)
{
    struct netreg_data *netreg_data = ofono_netreg_get_data(netreg);
    __ofono_watchlist_remove_item(netreg_data->nw_reg_status_watches, *id);
}

static void qti_store_reg_properties(mmclient_nw_reg_properties_t *reg_properties, struct netreg_data *data)
{
    if (reg_properties == NULL) {
        DBG("[%s] reg_properties is NULL", data->modemPath);
        return;
    }

    DBG("[%s] validity_mask %08X", data->modemPath, reg_properties->validity_mask);
    init_netreg_info(&(data->netreg_info));

    if (reg_properties->validity_mask & MMCLIENT_NW_REG_STATUS_MASK) {
        data->netreg_info.nwstatus = to_ofono_status(reg_properties->status);
        DBG("[%s] mm status %d, ofono status %d", data->modemPath, reg_properties->status, data->netreg_info.nwstatus);
        data->netreg_info.validity_mask |= MMCLIENT_NW_REG_STATUS_MASK;
    }

    if (reg_properties->validity_mask & MMCLIENT_NW_REG_LAC_MASK) {
        DBG("[%s] lac %d", data->modemPath, reg_properties->lac);
        data->netreg_info.lac = reg_properties->lac;
        data->netreg_info.validity_mask |= MMCLIENT_NW_REG_LAC_MASK;
    }

    if (reg_properties->validity_mask & MMCLIENT_NW_REG_CELL_ID_MASK) {
        DBG("[%s] ci %d", data->modemPath, reg_properties->cell_id);
        data->netreg_info.ci = reg_properties->cell_id;
        data->netreg_info.validity_mask |= MMCLIENT_NW_REG_CELL_ID_MASK;
    }

    if (reg_properties->validity_mask & MMCLIENT_NW_REG_TECH_MASK) {
        data->netreg_info.tech = to_ofono_tech(reg_properties->technology);
        DBG("[%s] mm tech %d, ofono tech %d", data->modemPath, reg_properties->technology, data->netreg_info.tech);
        data->netreg_info.validity_mask |= MMCLIENT_NW_REG_TECH_MASK;
    }

    if (reg_properties->validity_mask & MMCLIENT_NW_REG_OPERATOR_NAME_MASK) {
        DBG("[%s] operator name %s", data->modemPath, reg_properties->operator_name);
        strncpy(data->netreg_info.operator_name, reg_properties->operator_name, sizeof(data->netreg_info.operator_name));
        data->netreg_info.validity_mask |= MMCLIENT_NW_REG_OPERATOR_NAME_MASK;
    }

    if (reg_properties->validity_mask & MMCLIENT_NW_REG_MCC_MASK) {
        DBG("[%s] mcc %s", data->modemPath, reg_properties->mcc);
        strncpy(data->netreg_info.mcc, reg_properties->mcc, sizeof(data->netreg_info.mcc));
        data->netreg_info.validity_mask |= MMCLIENT_NW_REG_MCC_MASK;
    }

    if (reg_properties->validity_mask & MMCLIENT_NW_REG_MNC_MASK) {
        DBG("[%s] mnc %s", data->modemPath, reg_properties->mnc);
        strncpy(data->netreg_info.mnc, reg_properties->mnc, sizeof(data->netreg_info.mnc));
        data->netreg_info.validity_mask |= MMCLIENT_NW_REG_MNC_MASK;
    }

    if (reg_properties->validity_mask & MMCLIENT_NW_REG_SIGNAL_STRENGTH_MASK) {
        data->netreg_info.strength = dbm_to_strength(reg_properties->signal_strength);
        DBG("[%s] dbm: %d ofono signal strength %d", data->modemPath, reg_properties->signal_strength, data->netreg_info.strength);
        data->netreg_info.validity_mask |= MMCLIENT_NW_REG_SIGNAL_STRENGTH_MASK;
    }

}

static gboolean qti_retrive_nw_reg_properties(gpointer user_data)
{
    struct ofono_netreg *netreg = (struct ofono_netreg *)user_data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    mmclient_nw_reg_properties_t reg_properties;
    mmclient_status_t status;

    DBG("[%s] %s", data->modemPath, __func__);

    status = mmclient_nw_reg_get_properties(data->reg_handle, &reg_properties);
    DBG("[%s] mmclient_nw_reg_get_properties status=%d ", data->modemPath, status);

    if (status == MMCLIENT_FAILURE) {
        ofono_error("[%s] %s: failed to invoke mmclient_nw_reg_get_properties", data->modemPath, __func__);
        return FALSE;
    }
    DBG("[%s] MMClient lac %d ci %d mm status %d mm tech %d", data->modemPath, reg_properties.lac,
                reg_properties.cell_id, reg_properties.status, reg_properties.technology);
    qti_store_reg_properties(&reg_properties, data);

    return TRUE;
}

static void qti_nw_reg_status_watch_cb(gpointer data, gpointer user_data)
{
    struct ofono_watchlist_item *item = data;
    struct ofono_netreg *netreg = user_data;
    struct netreg_data *netreg_data = ofono_netreg_get_data(netreg);
    if (item->notify) {
        ((qti_nw_reg_status_change_cb) item->notify)(netreg,
            netreg_data->netreg_info.nwstatus, item->notify_data);
    }
}

static void qti_nw_status_notify(const struct ofono_error *error, int status, int lac,
                    int ci, int tech, void *user_data)
{
    struct ofono_netreg *netreg = user_data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);

    if (error->type != OFONO_ERROR_TYPE_NO_ERROR) {
        ofono_error("[%s] %s: Error during status notification", data->modemPath, __func__);
        return;
    }

    DBG("[%s] %s ofono status %d lac %d ci %d ofono tech %d", data->modemPath, __func__,
                status, lac, ci, tech);
    ofono_netreg_status_notify(netreg, status, lac, ci, tech);

    if (data->nw_reg_status_watches->items)
        g_slist_foreach(data->nw_reg_status_watches->items, qti_nw_reg_status_watch_cb, netreg);
}


static void qti_signal_strength_notify(const struct ofono_error *error,
                        int strength, void *user_data)
{
    struct ofono_netreg *netreg = user_data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);

    if (error->type != OFONO_ERROR_TYPE_NO_ERROR) {
        ofono_error("[%s] %s: Error during signal strength notification", data->modemPath, __func__);
        return;
    }

    DBG("[%s] %s strength %d", data->modemPath, __func__, strength);
    ofono_netreg_strength_notify(netreg, strength);
}

static void qti_registration_status(struct ofono_netreg *netreg,
                ofono_netreg_status_cb_t cb, void *user_data);

static void qti_signal_strength(struct ofono_netreg *netreg,
                ofono_netreg_strength_cb_t cb, void *user_data);

static gboolean qti_get_nw_status_updates(gpointer user_data)
{
    struct ofono_netreg *netreg = (struct ofono_netreg *)user_data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);

    DBG("[%s] %s %p", data->modemPath, __func__, user_data);
    qti_registration_status(netreg, qti_nw_status_notify, netreg);

    data->nw_status_update_src_id = 0;
    return FALSE;
}

static gboolean qti_get_signal_strength_updates(gpointer user_data)
{
    struct ofono_netreg *netreg = (struct ofono_netreg *)user_data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);

    DBG("[%s] %s %p", data->modemPath, __func__, user_data);
    qti_signal_strength(netreg, qti_signal_strength_notify, netreg);

    data->nw_signal_strength_update_src_id = 0;
    return FALSE;
}


static void qti_mmclient_nw_reg_ind_cb_fn_t(mmclient_nw_reg_properties_t *nw_reg_properties, void *user_data)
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

    data = user_data;

    g_rec_mutex_lock(&lock);
    DBG("netreg locked");

    netreg = g_hash_table_lookup(hash_netreg, data);
    if (netreg == NULL) {
        DBG("Can not find the netreg: %p", data);
        goto finish;
    }

    DBG("[%s] %s %p", data->modemPath, __func__, user_data);

    if (nw_reg_properties->validity_mask & MMCLIENT_NW_REG_STATUS_MASK) {
        data->nw_status_update_src_id = g_idle_add(qti_get_nw_status_updates, netreg);
        DBG("[%s] %s network status changed. nw_status_update_src_id: %d",
                data->modemPath, __func__, data->nw_status_update_src_id);

    }
    else if (nw_reg_properties->validity_mask & MMCLIENT_NW_REG_SIGNAL_STRENGTH_MASK) {

        data->nw_signal_strength_update_src_id = g_idle_add(qti_get_signal_strength_updates, netreg);
        DBG("[%s] %s signal strength change. nw_signal_strength_update_src_id: %d",
                data->modemPath, __func__, data->nw_signal_strength_update_src_id);
    }
    else {
    }

finish:
    g_rec_mutex_unlock(&lock);
    DBG("netreg unlocked");
}

static void qti_mmclient_nw_reg_scan_cb_fn_t( mmclient_nw_reg_scanned_operators_t *scanned_operators, void* userdata)
{
    int i;
    struct cb_data *cbd = userdata;
    ofono_netreg_operator_list_cb_t cb = cbd->cb;
    struct ofono_netreg *netreg = NULL;
    struct netreg_data *data = cbd->data;
    struct ofono_network_operator *list = NULL;
    int num_operators = scanned_operators->num_operators;

    g_rec_mutex_lock(&lock);
    DBG("gprs-context locked");

    netreg = g_hash_table_lookup(hash_netreg, data);
    if (netreg == NULL) {
        DBG("Can not find the netreg: %p", data);
        goto finish;
    }

    list = g_try_new0(struct ofono_network_operator, num_operators);
    if (!list) {
        DBG("[%s] %s", data->modemPath, __func__);
        CALLBACK_WITH_FAILURE(cb, 0, NULL, netreg);
        goto finish;
    }

    for ( i = 0; i < num_operators; i++) {
        strncpy(list[i].name, scanned_operators->operators[i].operator_name, sizeof(list[i].name));
        strncpy(list[i].mcc, scanned_operators->operators[i].mcc, sizeof(list[i].mcc));
        strncpy(list[i].mnc, scanned_operators->operators[i].mnc, sizeof(list[i].mnc));
        list[i].status = to_ofono_status(scanned_operators->operators[i].status);
        list[i].tech = to_ofono_tech(scanned_operators->operators[i].technology);

        DBG("[%s]%s (%s:%s) status %d tech :%d  %s",data->modemPath, list[i].name,list[i].mcc, list[i].mnc, list[i].status, list[i].tech, __func__);
    }
    CALLBACK_WITH_SUCCESS(cb, num_operators, list, netreg);
    g_free(list);

finish:
    g_rec_mutex_unlock(&lock);
    DBG("netreg unlocked");
}

static gboolean qti_get_registration_status_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_netreg *netreg = (struct ofono_netreg *)retry_data->data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    ofono_netreg_status_cb_t cb = retry_data->user_cb;

    if (result == QTI_SUCCESS) {
        DBG("[%s] lac %d ci %d ofono status %d ofono tech %d", data->modemPath,
                    data->netreg_info.lac, data->netreg_info.ci,
                    data->netreg_info.nwstatus, data->netreg_info.tech);
        CALLBACK_WITH_SUCCESS(cb, data->netreg_info.nwstatus, data->netreg_info.lac,
                data->netreg_info.ci, data->netreg_info.tech, retry_data->user_data);
    }
    else {
        ofono_error("[%s] %s: failed to get registration status", data->modemPath, __func__);
        CALLBACK_WITH_FAILURE(cb, -1, -1, -1, -1, retry_data->user_data);
    }

    retry_data->retry_src_id = 0;
    data->retry_data_list = qti_retry_data_list_remove(data->modemPath, data->retry_data_list, retry_data);
}

static gboolean qti_get_registration_status(gpointer user_data)
{
    struct ofono_netreg *netreg = (struct ofono_netreg *)user_data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    gboolean retval;

    retval = qti_retrive_nw_reg_properties(netreg);
    if (retval == FALSE) {
        ofono_error("[%s] %s: failed to get registration status data", data->modemPath, __func__);
        return FALSE;
    }

    DBG("[%s] netreg_info.validity_mask %08X", data->modemPath, data->netreg_info.validity_mask);

    if (data->netreg_info.validity_mask & MMCLIENT_NW_REG_STATUS_MASK) {
        DBG("[%s] %s: registration status exists", data->modemPath, __func__);
        return TRUE;
    }
    else {
        ofono_error("[%s] %s: failed to get registration status data", data->modemPath, __func__);
        return FALSE;
    }
}


static void qti_registration_status(struct ofono_netreg *netreg,
                ofono_netreg_status_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    struct qti_retry_data* reg_status_retry_data = NULL;

    DBG("[%s] %s", data->modemPath, __func__);

    reg_status_retry_data = g_try_new0(struct qti_retry_data, 1);

    reg_status_retry_data->retries = &(data->nw_reg_get_properties_retries);
    reg_status_retry_data->maxRetries = MAX_GET_NW_REG_PROPERTIES_RETRIES;
    reg_status_retry_data->timeout = GET_NW_REG_PROPERTIES_RETRY_TIME_S;
    reg_status_retry_data->func = qti_get_registration_status;
    reg_status_retry_data->cb = qti_get_registration_status_cb;
    reg_status_retry_data->data = netreg;

    reg_status_retry_data->user_cb = cb;
    reg_status_retry_data->user_data = user_data;
    snprintf(reg_status_retry_data->name, sizeof(reg_status_retry_data->name),
            "[%s] trying to get registration status", data->modemPath);

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                        data->retry_data_list, reg_status_retry_data);
    qti_retry_method_invoke(reg_status_retry_data);
}

static gboolean qti_get_current_operator_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_netreg *netreg = (struct ofono_netreg *)retry_data->data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    ofono_netreg_operator_cb_t cb = retry_data->user_cb;
    struct ofono_network_operator *operator = g_try_new0(struct ofono_network_operator, 1);

    if (result == QTI_SUCCESS) {

        strncpy(operator->name, data->netreg_info.operator_name, sizeof(operator->name));
        strncpy(operator->mcc, data->netreg_info.mcc, sizeof(operator->mcc));
        strncpy(operator->mnc, data->netreg_info.mnc, sizeof(operator->mnc));
        operator->tech = data->netreg_info.tech;
        operator->status = data->netreg_info.nwstatus;

        DBG("[%s] %s name: %s mcc: %s mnc: %s ofono status %d ofono tech %d",
                    data->modemPath, __func__, operator->name,
                    operator->mcc, operator->mnc, operator->status, operator->tech);
        CALLBACK_WITH_SUCCESS(cb, operator, retry_data->user_data);
    }
    else {
        ofono_error("[%s] %s: failed to get current operator", data->modemPath, __func__);
        CALLBACK_WITH_FAILURE(cb, NULL, retry_data->user_data);
    }

    g_free(operator);

    retry_data->retry_src_id = 0;
    data->retry_data_list = qti_retry_data_list_remove(data->modemPath, data->retry_data_list, retry_data);
}

static gboolean qti_get_current_operator(gpointer user_data)
{
    struct ofono_netreg *netreg = (struct ofono_netreg *)user_data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    gboolean retval;

    retval = qti_retrive_nw_reg_properties(netreg);
    if (retval == FALSE) {
        ofono_error("[%s] %s: failed to get current operator data", data->modemPath, __func__);
        return FALSE;
    }

    DBG("[%s] netreg_info.validity_mask %08X", data->modemPath, data->netreg_info.validity_mask);

    if ((data->netreg_info.validity_mask & MMCLIENT_NW_REG_STATUS_MASK)
            && (data->netreg_info.validity_mask & MMCLIENT_NW_REG_OPERATOR_NAME_MASK)
            && (data->netreg_info.validity_mask & MMCLIENT_NW_REG_MCC_MASK)
            && (data->netreg_info.validity_mask & MMCLIENT_NW_REG_MNC_MASK)) {
        DBG("[%s] %s: current operator data exists", data->modemPath, __func__);
        return TRUE;
    }
    else {
        ofono_error("[%s] %s: failed to get current operator data", data->modemPath, __func__);
        return FALSE;
    }
    return retval;
}

static void qti_current_operator(struct ofono_netreg *netreg, ofono_netreg_operator_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    struct qti_retry_data* operator_retry_data = NULL;

    DBG("[%s] %s", data->modemPath, __func__);

    operator_retry_data = g_try_new0(struct qti_retry_data, 1);

    operator_retry_data->retries = &(data->nw_reg_get_properties_retries);
    operator_retry_data->maxRetries = MAX_GET_NW_REG_PROPERTIES_RETRIES;
    operator_retry_data->timeout = GET_NW_REG_PROPERTIES_RETRY_TIME_S;
    operator_retry_data->func = qti_get_current_operator;
    operator_retry_data->cb = qti_get_current_operator_cb;
    operator_retry_data->data = netreg;

    operator_retry_data->user_cb = cb;
    operator_retry_data->user_data = user_data;
    snprintf(operator_retry_data->name, sizeof(operator_retry_data->name),
            "[%s] trying to get current operator", data->modemPath);

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                        data->retry_data_list, operator_retry_data);
    qti_retry_method_invoke(operator_retry_data);
}


static void qti_list_operators(struct ofono_netreg *netreg,
            ofono_netreg_operator_list_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    struct cb_data *cbd = cb_data_new(cb, data);
    mmclient_status_t status;

    DBG("[%s] %s", data->modemPath, __func__);

    status = mmclient_nw_reg_scan_operators(data->reg_handle, qti_mmclient_nw_reg_scan_cb_fn_t, cbd);
    if (status == MMCLIENT_FAILURE) {
        CALLBACK_WITH_FAILURE(cb, 0, NULL, user_data);
        g_free(cbd);
    }
}

static void qti_register_auto(struct ofono_netreg *netreg,
                ofono_netreg_register_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    mmclient_status_t status;
    mmclient_nw_reg_register_network_info_t network_info;

    DBG("[%s] %s", data->modemPath, __func__);

    memset(&network_info, 0, sizeof(network_info));
    network_info.system_sel_pref = MMCLIENT_NW_REG_SEL_PREF_AUTO;

    status = mmclient_nw_reg_register_network(data->reg_handle, &network_info);
    DBG("[%s] %s mmclient_nw_reg_register_network status=%d ", data->modemPath, __func__, status);

    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, user_data);
    else
        CALLBACK_WITH_FAILURE(cb, user_data);
}

static void qti_register_manual(struct ofono_netreg *netreg,
                const char *mcc, const char *mnc,
                ofono_netreg_register_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    mmclient_status_t status;
    mmclient_nw_reg_register_network_info_t network_info;

    DBG("[%s] %s", data->modemPath, __func__);

    memset(&network_info, 0, sizeof(network_info));
    network_info.system_sel_pref = MMCLIENT_NW_REG_SEL_PREF_MANUAL;
    strncpy(network_info.mcc, mcc, sizeof(network_info.mcc));
    strncpy(network_info.mnc, mnc, sizeof(network_info.mnc));

    status = mmclient_nw_reg_register_network(data->reg_handle, &network_info);
    DBG("[%s] %s mmclient_nw_reg_register_network status=%d ", data->modemPath, __func__, status);

    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, user_data);
    else
        CALLBACK_WITH_FAILURE(cb, user_data);
}

static gboolean qti_get_signal_strength_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_netreg *netreg = (struct ofono_netreg *)retry_data->data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    ofono_netreg_strength_cb_t cb = retry_data->user_cb;

    if (result == QTI_SUCCESS) {

        DBG("[%s] %s strength: %d", data->modemPath, __func__,
                               data->netreg_info.strength);
        CALLBACK_WITH_SUCCESS(cb, data->netreg_info.strength, retry_data->user_data);
    }
    else {
        ofono_error("[%s] %s: failed to get signal strength", data->modemPath, __func__);
        CALLBACK_WITH_FAILURE(cb, -1, retry_data->user_data);
    }

    retry_data->retry_src_id = 0;
    data->retry_data_list = qti_retry_data_list_remove(data->modemPath, data->retry_data_list, retry_data);
}

static gboolean qti_get_signal_strength(gpointer user_data)
{
    struct ofono_netreg *netreg = (struct ofono_netreg *)user_data;
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    gboolean retval;

    retval = qti_retrive_nw_reg_properties(netreg);
    if (retval == FALSE) {
        ofono_error("[%s] %s: failed to get signal strength data", data->modemPath, __func__);
        return FALSE;
    }

    retval = data->netreg_info.validity_mask & MMCLIENT_NW_REG_SIGNAL_STRENGTH_MASK;

    if (retval) {
        DBG("[%s] %s: signal strength data exists", data->modemPath, __func__);
    }
    else {
        ofono_error("[%s] %s: failed to get signal strength data", data->modemPath, __func__);
    }
    return retval;
}


static void qti_signal_strength(struct ofono_netreg *netreg,
                ofono_netreg_strength_cb_t cb, void *user_data)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    struct qti_retry_data* signal_retry_data = NULL;

    DBG("[%s] %s", data->modemPath, __func__);

    signal_retry_data = g_try_new0(struct qti_retry_data, 1);

    signal_retry_data->retries = &(data->nw_reg_get_properties_retries);
    signal_retry_data->maxRetries = MAX_GET_NW_REG_PROPERTIES_RETRIES;
    signal_retry_data->timeout = GET_NW_REG_PROPERTIES_RETRY_TIME_S;
    signal_retry_data->func = qti_get_signal_strength;
    signal_retry_data->cb = qti_get_signal_strength_cb;
    signal_retry_data->data = netreg;

    signal_retry_data->user_cb = cb;
    signal_retry_data->user_data = user_data;
    snprintf(signal_retry_data->name, sizeof(signal_retry_data->name),
            "[%s] trying to get signal strength", data->modemPath);

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                        data->retry_data_list, signal_retry_data);
    qti_retry_method_invoke(signal_retry_data);
}


static gboolean qti_ofono_netreg_register(gpointer user)
{
    struct ofono_netreg *netreg = user;
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    DBG("[%s] %s", data->modemPath, __func__);
    ofono_netreg_register(netreg);

    data->netreg_register_src_id = 0;
    return FALSE;
}
static int qti_netreg_probe(struct ofono_netreg *netreg,
                unsigned int vendor, void *user_data)
{
    struct netreg_data *data = g_new0(struct netreg_data, 1);
    if (data == NULL)
        return -1;

    mmclient_status_t status;
    struct qti_data *qti_data = user_data;

    data->nw_reg_status_watches = __ofono_watchlist_new(g_free);
    data->modemPath = ofono_modem_get_path(qti_data->modem);
    data->nw_status_update_src_id = 0;
    data->nw_signal_strength_update_src_id = 0;

    ofono_netreg_set_data(netreg, data);
    DBG("[%s] %s", data->modemPath, __func__);

    g_rec_mutex_lock(&lock);
    DBG("netreg locked");
    g_hash_table_insert(hash_netreg, data, netreg);
    DBG("Added netreg %p", netreg);
    g_rec_mutex_unlock(&lock);
    DBG("netreg unlocked");

    qti_data->netreg = netreg;

    if (qti_data->reg_handle != NULL) {
        data->reg_handle = qti_data->reg_handle;
        DBG("[%s] %s reg_handle: %p netreg: %p", data->modemPath, __func__, data->reg_handle, netreg);
    } else {
        data->reg_handle = mmclient_nw_reg_get_srvc_hndl(qti_data->nad_handle, NULL, &status);
        if (data->reg_handle == NULL || status != MMCLIENT_SUCCESS) {
            ofono_error("[%s] %s: failed to get reg handler", data->modemPath, __func__);
            return -1;
        }
        qti_data->reg_handle = data->reg_handle;
        DBG("[%s] %s reg_handle: %p netreg: %p", data->modemPath, __func__, data->reg_handle, netreg);
    }
    DBG("[%s] %s reg_handle: %p netreg: %p", data->modemPath, __func__, data->reg_handle, netreg);

    mmclient_nw_reg_validity_mask_t valid_mask =
                MMCLIENT_NW_REG_STATUS_MASK
                | MMCLIENT_NW_REG_SIGNAL_STRENGTH_MASK;

    status = mmclient_nw_reg_properties_register_ind(data->reg_handle,
            qti_mmclient_nw_reg_ind_cb_fn_t, valid_mask, data);

    if (status == MMCLIENT_FAILURE) {
        ofono_error("[%s] %s: failed to  register properties ind", data->modemPath, __func__);
        return -1;
    }

    data->netreg_register_src_id = g_idle_add(qti_ofono_netreg_register, netreg);
    DBG("[%s] %s netreg_register_src_id: %d", data->modemPath, __func__, data->netreg_register_src_id);
    return 0;
}

static void qti_netreg_remove(struct ofono_netreg *netreg)
{
    struct netreg_data *data = ofono_netreg_get_data(netreg);
    mmclient_status_t status;
    DBG("[%s] %s", data->modemPath, __func__);

    g_rec_mutex_lock(&lock);
    DBG("netreg locked");
    g_hash_table_remove(hash_netreg, data);
    DBG("removed netreg: %p", data);

    ofono_netreg_set_data(netreg, NULL);
    DBG("[%s] %s: release  reg handler %p",
            data->modemPath, __func__, data->reg_handle);
    status = mmclient_nw_reg_release_srvc_hndl(data->reg_handle);
    if (status == MMCLIENT_FAILURE)
        ofono_error("[%s] %s: Failed to release  reg handler", data->modemPath, __func__);
    __ofono_watchlist_free(data->nw_reg_status_watches);

    if (data->netreg_register_src_id > 0) {
        DBG("[%s] %s: netreg_register_src_id %d",
                data->modemPath, __func__, data->netreg_register_src_id);
        g_source_remove(data->netreg_register_src_id);
    }

    if (data->nw_status_update_src_id > 0) {
        DBG("[%s] %s: nw_status_update_src_id %d",
                data->modemPath, __func__, data->nw_status_update_src_id);
        g_source_remove(data->nw_status_update_src_id);
    }
    if (data->nw_signal_strength_update_src_id > 0) {
        DBG("[%s] %s: nw_signal_strength_update_src_id %d",
                data->modemPath, __func__, data->nw_signal_strength_update_src_id);
        g_source_remove(data->nw_signal_strength_update_src_id);
    }

    while (data->retry_data_list != NULL) {
        struct qti_retry_data* retry_data = (struct qti_retry_data*)data->retry_data_list->data;
        data->retry_data_list = qti_retry_data_list_remove(data->modemPath, data->retry_data_list,  retry_data);
    }

    g_free(data);
    g_rec_mutex_unlock(&lock);
    DBG("netreg unlocked");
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
    hash_netreg = g_hash_table_new(g_direct_hash, g_direct_equal);
}

void qti_netreg_exit(void)
{
    g_hash_table_destroy(hash_netreg);
    ofono_netreg_driver_unregister(&driver);
}
