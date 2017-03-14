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

#include <string.h>
#include <stdio.h>
#include <gdbus.h>
#include "ofono.h"
#include "common.h"
#include <ofono/log.h>
#include <ofono/modem.h>
#include <ofono/sim.h>
#include <plugins/qti.h>
#include "qtimodem.h"
#include "simutil.h"
#include <time.h>

#define EF_STATUS_INVALIDATED 0
#define EF_STATUS_VALID 1

#define MAX_SIM_HANDLE_RETRIES 20
#define SIM_HANDLE_RETRY_TIME_S 5

#define MAX_GET_SIM_PROPERTIES_RETRIES 20
#define GET_SIM_PROPERTIES_RETRY_TIME_S 5

#define MAX_SIM_REGISTER_CALLBACK_RETRIES 5
#define SIM_REGISTER_CALLBACK_RETRY_TIME_S 5


struct sim_data
{
    struct ofono_modem *modem;
    mmclient_nad_hndl_t nad_handle;
    mmclient_sim_hndl_t sim_handle;
    bool card_present;
    uint8_t  passwd_state;
    mmclient_sim_properties_t sim_info;
    char operator_name[MMCLIENT_OPERATOR_NAME_LEN + 1];
    mmclient_sim_lock_pin_info_t  *lock_pin_info;
    mmclient_sim_enter_pin_info_t  *enter_pin_info;
    mmclient_sim_reset_pin_info_t  *reset_pin_info;
    int retries[OFONO_SIM_PASSWORD_INVALID];
    const char *modemPath;
    int sim_handle_retries;
    int sim_register_ind_cb_retries;
    int sim_get_properties_retries;
};

mmclient_sim_availability_t *sim_status = NULL;
static const char mnc_length_data[] = {0, 0, 0, MMCLIENT_MCC_LEN};

static gboolean qti_retrive_sim_properties(gpointer user_data)
{
    struct ofono_sim *sim = (struct ofono_sim *)user_data;
    struct sim_data *data = ofono_sim_get_data(sim);
    mmclient_status_t status;

    DBG("[%s]", data->modemPath);

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_sim_get_properties,
                 MMCLIENT_SIM_GET_PROPERTIES)(data->sim_handle, &(data->sim_info));
    DBG("[%s] mmclient_sim_get_properties status=%d ", data->modemPath, status);
    if (status == MMCLIENT_SUCCESS) {
        DBG("[%s] Succeeded calling mmclient_sim_get_properties", data->modemPath);
        return TRUE;
    }
    else {
        DBG("[%s] qti_get_sim_status: failed to calling mmclient_sim_get_properties", data->modemPath);
        return FALSE;
    }

}

gboolean qti_read_imsi_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_sim *sim = (struct ofono_sim *)retry_data->data;
    struct sim_data *sd = ofono_sim_get_data(sim);
    ofono_sim_imsi_cb_t cb = retry_data->user_cb;

    if (result == QTI_SUCCESS) {
        DBG("[%s] imsi= : %s",  sd->modemPath, sd->sim_info.imsi);
        CALLBACK_WITH_SUCCESS(cb, sd->sim_info.imsi, retry_data->user_data);
    }
    else {
        ofono_error("[%s] [%s] can not get imsi",  sd->modemPath, __func__);
        CALLBACK_WITH_FAILURE(cb, NULL, retry_data->user_data);
    }

    g_free(retry_data);
}


static void qti_read_imsi(struct ofono_sim *sim, ofono_sim_imsi_cb_t cb, void *user_data)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_imsi_retry_data;

    sim_imsi_retry_data = g_try_new0(struct qti_retry_data, 1);

    sim_imsi_retry_data->retries = &(data->sim_get_properties_retries);
    sim_imsi_retry_data->maxRetries = MAX_GET_SIM_PROPERTIES_RETRIES;
    sim_imsi_retry_data->timeout = GET_SIM_PROPERTIES_RETRY_TIME_S;
    sim_imsi_retry_data->func = qti_retrive_sim_properties;
    sim_imsi_retry_data->cb = qti_read_imsi_cb;
    sim_imsi_retry_data->data = sim;

    sim_imsi_retry_data->user_cb = cb;
    sim_imsi_retry_data->user_data = user_data;
    snprintf(sim_imsi_retry_data->name, sizeof(sim_imsi_retry_data->name),
            "[%s] trying to get sim imsi", data->modemPath);

    qti_retry_method_invoke(sim_imsi_retry_data);

}

static void qti_read_file_info(struct ofono_sim *sim, int fileid,
                                const unsigned char *path,
                                unsigned int path_len,
                                ofono_sim_file_info_cb_t cb, void *data)
{
    struct sim_data *sim_data = ofono_sim_get_data(sim);
    struct qti_data *qti_data = ofono_modem_get_data(sim_data->modem);
    struct ofono_netreg *netreg = qti_data->netreg;

    int retval;
    long len;
    enum ofono_sim_file_structure file_structure = OFONO_SIM_FILE_STRUCTURE_TRANSPARENT;
    unsigned char access[3] = { 0x00, 0x00, 0x00 };
    DBG("[%s] [%s] %04x", sim_data->modemPath, __func__, fileid);

    switch (fileid)
    {
    case SIM_EFSPN_FILEID:
        retval = qti_get_operator(netreg, sim_data->operator_name, sizeof(sim_data->operator_name));
        if (retval == 0) {
            DBG("[%s] [%s] SIM_EFSPN_FILEID success", sim_data->modemPath, __func__);
            len = strlen(sim_data->operator_name) + 1; // count the white space
            CALLBACK_WITH_SUCCESS(cb, len, file_structure, 0, access, EF_STATUS_VALID, data);
        } else {
            ofono_error("[%s] [%s] SIM_EFSPN_FILEID failure", sim_data->modemPath, __func__);
            CALLBACK_WITH_FAILURE(cb, -1, -1, -1, NULL, 0, data);
        }
        break;

    case SIM_EFAD_FILEID:
        DBG("[%s] [%s] SIM_EFAD_FILEID success", sim_data->modemPath, __func__);
        len = sizeof(mnc_length_data);
        CALLBACK_WITH_SUCCESS(cb, len, file_structure, 0, access,
                    EF_STATUS_VALID, data);
        break;

    default:
        CALLBACK_WITH_FAILURE(cb, -1, -1, -1, NULL, 0, data);
        break;
    }
}

static void qti_read_file_transparent(struct ofono_sim *sim, int fileid,
                int start, int length,
                const unsigned char *path,
                unsigned int path_len,
                ofono_sim_read_cb_t cb, void *data)
{
    struct sim_data *sim_data = ofono_sim_get_data(sim);
    DBG("[%s] [%s] %04x", sim_data->modemPath, __func__, fileid);
    char name[MMCLIENT_OPERATOR_NAME_LEN + 2];

    switch (fileid) {
    case SIM_EFSPN_FILEID:

        DBG("[%s] [%s] SIM_EFSPN_FILEID success", sim_data->modemPath, __func__);
        sprintf(name, " %s", sim_data->operator_name);
        CALLBACK_WITH_SUCCESS(cb, name, strlen(name), data);
        break;

    case SIM_EFAD_FILEID:

        DBG("[%s] [%s] SIM_EFAD_FILEID success", sim_data->modemPath, __func__);
        CALLBACK_WITH_SUCCESS(cb, mnc_length_data, sizeof(mnc_length_data), data);
        break;

    default:
        CALLBACK_WITH_FAILURE(cb, NULL, 0, data);
        break;
    }

}

static void qti_query_pin_retries(struct ofono_sim *sim, ofono_sim_pin_retries_cb_t cb, void *user_data)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    DBG("[%s] pin_retries: passwd state %d", data->modemPath, data->passwd_state);

    if (data->passwd_state == OFONO_SIM_PASSWORD_INVALID) {
        CALLBACK_WITH_FAILURE(cb, NULL, user_data);
        return;
    }
    CALLBACK_WITH_SUCCESS(cb, data->retries, user_data);
}

static void qti_query_passwd_state(struct ofono_sim *sim,ofono_sim_passwd_cb_t cb, void *user_data)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    DBG("[%s] query passwd state %d", data->modemPath, data->passwd_state);

    if (data->passwd_state == OFONO_SIM_PASSWORD_INVALID) {
        CALLBACK_WITH_FAILURE(cb, -1, user_data);
        return;
    }
    CALLBACK_WITH_SUCCESS(cb,  data->passwd_state, user_data);
}

static void qti_pin_send(struct ofono_sim * sim, const char * passwd, ofono_sim_lock_unlock_cb_t cb, void * data)
{
    struct sim_data *sd= ofono_sim_get_data(sim);

    mmclient_status_t status;
    DBG("[%s]", sd->modemPath);
    sd->enter_pin_info->type = UIM_PIN_ID_UNIVERSAL;
    sd->enter_pin_info->pin_len = strlen(passwd);
    strncpy(sd->enter_pin_info->pin, passwd, sd->enter_pin_info->pin_len);

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_sim_enter_pin,
                                  MMCLIENT_SIM_ENTER_PIN)(sd->sim_handle, sd->enter_pin_info);

    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, data);
    else
        CALLBACK_WITH_FAILURE(cb, data);
}

static void qti_pin_send_puk(struct ofono_sim *sim, const char *puk,
                const char *passwd,
                ofono_sim_lock_unlock_cb_t cb, void *data)
{
    struct sim_data *sd = ofono_sim_get_data(sim);
    mmclient_status_t status;
    sd->reset_pin_info->type = UIM_PIN_ID_UNIVERSAL;
    sd->reset_pin_info->puk_len = strlen(puk);
    sd->reset_pin_info->new_pin_len = strlen(passwd);
    strncpy(sd->reset_pin_info->new_pin, passwd, sd->reset_pin_info->new_pin_len);
    strncpy(sd->reset_pin_info->puk, puk, sd->reset_pin_info->puk_len);

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_sim_reset_pin,
                                 MMCLIENT_SIM_RESET_PIN)(sd->sim_handle, sd->reset_pin_info);

    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, data);
    else
        CALLBACK_WITH_FAILURE(cb, data);
}

static void qti_pin_enable(struct ofono_sim *sim,
                enum ofono_sim_password_type passwd_type,
                int enable, const char *passwd,
                ofono_sim_lock_unlock_cb_t cb, void *data)
{
    struct sim_data *sd = ofono_sim_get_data(sim);
    mmclient_status_t status;
    DBG("[%s]", sd->modemPath);
    if (enable == 1)
        sd->lock_pin_info->pin_operation = UIM_PIN_OPERATION_DISABLE;
    else
        sd->lock_pin_info->pin_operation = UIM_PIN_OPERATION_ENABLE;

    switch (passwd_type) {
    case OFONO_SIM_PASSWORD_PHSIM_PIN:
        sd->lock_pin_info->type = UIM_PIN_ID_1;
        break;
    case OFONO_SIM_PASSWORD_SIM_PIN2:
        sd->lock_pin_info->type = UIM_PIN_ID_2;
        break;
    case OFONO_SIM_PASSWORD_PHCORP_PIN:
        sd->lock_pin_info->type = UIM_PIN_ID_HIDDEN_KEY;
        break;
    case OFONO_SIM_PASSWORD_PHSP_PIN:
        sd->lock_pin_info->type = UIM_PIN_ID_UNIVERSAL;
        break;
    }
    sd->lock_pin_info->pin_len = strlen(passwd);
    if (passwd == NULL) {
        ofono_error(" lock pin is NULL ");
        return ;
    } else {
        strncpy(sd->lock_pin_info->pin, passwd, sd->lock_pin_info->pin_len);
    }

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_sim_set_pin_protection,
        MMCLIENT_SIM_SET_PIN_PROTECTION)(sd->sim_handle, sd->lock_pin_info);

    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, data);
    else
        CALLBACK_WITH_FAILURE(cb, data);
}

void qti_mmclient_sim_cb_func_t(mmclient_sim_availability_t sim_avail, void* user_data)
{
    struct ofono_sim *sim;
    struct sim_data *sd;
    if (user_data == NULL) {
        ofono_error("[%s] invalid mmclient_sim_cb. user_data is NULL ",  __func__);
        return;
    }
    sim = user_data;
    sd = ofono_sim_get_data(sim);

    if (sd == NULL) {
        ofono_info("[%s] invalid mmclient_sim_cb. sim data is NULL ",  __func__);
        return;
    }

    DBG("[%s] SIM state (%u)", sd->modemPath, sim_avail);

    switch (sim_avail) {
    case MMCLIENT_SIM_ABSENT:
        ofono_info("[%s] SIM card is absent !", sd->modemPath);
        sd->card_present = false;
        ofono_sim_inserted_notify(sim, FALSE);
        break;

    case MMCLIENT_SIM_PRESENT:
    case MMCLIENT_SIM_READY:
    case MMCLIENT_SIM_LOCKED_OUT:
    case MMCLIENT_SIM_RESETTING:
        ofono_info("[%s] SIM card is present !", sd->modemPath);
        sd->card_present = true;
        ofono_sim_inserted_notify(sim, TRUE);
        break;

    default:
        ofono_error("[%s] %s: bad SIM state (%u)", sd->modemPath, __func__, sim_avail);
        break;
    }
}

static void qti_store_sim_properties(mmclient_sim_properties_t *sim_properties, struct sim_data *sd)
{
    if (sim_properties == NULL) {
        DBG("[%s] sim_properties is NULL", sd->modemPath);
        return;
    }

    if (sim_properties->availability != MMCLIENT_SIM_READY) {
        DBG("[%s] sim_properties data only valid when in MMCLIENT_SIM_READY state", sd->modemPath);
        return;
    }

    {
        strncpy(sd->sim_info.imsi, sim_properties->imsi, MMCLIENT_IMSI_LEN);
        DBG("[%s] imsi %s", sd->modemPath, sd->sim_info.imsi);
    }

    {
        strncpy(sd->sim_info.mcc, sim_properties->mcc, MMCLIENT_MCC_LEN);
        DBG("[%s] mcc  %s", sd->modemPath, sd->sim_info.mcc);
    }

    {
        strncpy(sd->sim_info.mnc,sim_properties->mnc, MMCLIENT_MNC_LEN);
        DBG("[%s] mnc %s",sd->modemPath, sd->sim_info.mnc);
    }

    {
        if (sd->sim_info.subscription_numbers != NULL) {
            g_free(sd->sim_info.subscription_numbers);
        }

        sd->sim_info.subscription_numbers_len = sim_properties->subscription_numbers_len;
        sd->sim_info.subscription_numbers = g_strndup(sim_properties->subscription_numbers,
            sim_properties->subscription_numbers_len);

        DBG("[%s]subscription %s", sd->modemPath, sd->sim_info.subscription_numbers);
    }

    {
        if (sd->sim_info.pref_language != NULL)
            g_free(sd->sim_info.pref_language);

        sd->sim_info.pref_language_len= sim_properties->pref_language_len;
        sd->sim_info.pref_language = g_strndup(sim_properties->pref_language,
            sim_properties->pref_language_len);

        DBG("[%s] pref_language %s", sd->modemPath, sd->sim_info.pref_language);
    }
}

static void qti_mmclient_sim_ind_cb_fn_t(mmclient_sim_properties_t *sim_properties, void *user_data)
{
    struct ofono_sim *sim;
    struct sim_data *sd;
    if (sim_properties == NULL) {
        ofono_error("[%s] invalid mmclient_sim_ind_cb callback. sim_properties is NULL ",  __func__);
        return;
    }
    if (user_data == NULL) {
        ofono_error("[%s] invalid mmclient_sim_ind_cb callback. user_data is NULL ",  __func__);
        return;
    }

    sim = user_data;
    sd = ofono_sim_get_data(sim);

    if (sd == NULL) {
        ofono_info("[%s] invalid mmclient_sim_ind_cb. sim data is NULL ",  __func__);
        return;
    }

    DBG("[%s] qti_mmclient_sim_ind_cb_fn_t", sd->modemPath);
    qti_store_sim_properties(sim_properties, sd);
}


gboolean qti_get_sim_status_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_sim *sim = (struct ofono_sim *)retry_data->data;
    struct sim_data *data = ofono_sim_get_data(sim);

    if (result == QTI_SUCCESS) {
        DBG("[%s] sim availability=%d", data->modemPath, data->sim_info.availability);
        qti_mmclient_sim_cb_func_t(data->sim_info.availability, sim);
    }
    else {

    }

    g_free(retry_data);
}



gboolean qti_register_sim_ind_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_sim *sim = (struct ofono_sim *)retry_data->data;
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_status_retry_data;

    if (result == QTI_SUCCESS) {

        sim_status_retry_data = g_try_new0(struct qti_retry_data, 1);

        sim_status_retry_data->retries = &(data->sim_get_properties_retries);
        sim_status_retry_data->maxRetries = MAX_GET_SIM_PROPERTIES_RETRIES;
        sim_status_retry_data->timeout = GET_SIM_PROPERTIES_RETRY_TIME_S;
        sim_status_retry_data->func = qti_retrive_sim_properties;
        sim_status_retry_data->cb = qti_get_sim_status_cb;
        sim_status_retry_data->data = sim;
        snprintf(sim_status_retry_data->name, sizeof(sim_status_retry_data->name),
                "[%s] trying to get sim status", data->modemPath);

        qti_retry_method_invoke(sim_status_retry_data);
    }
    else {

    }

    g_free(retry_data);
}

static gboolean qti_register_sim_ind(gpointer user_data)
{
    struct ofono_sim *sim = (struct ofono_sim *)user_data;
    struct sim_data *data = ofono_sim_get_data(sim);

    mmclient_status_t status;
    mmclient_sim_properties_validity_mask_t sim_valid_mask;

    DBG("[%s]", data->modemPath);

    /* register the callback */
    sim_valid_mask = MMCLIENT_SIM_CARD_PRESENT_MASK
                   | MMCLIENT_SIM_IMSI_MASK
                   | MMCLIENT_SIM_MCC_MASK
                   | MMCLIENT_SIM_MNC_MASK
                   | MMCLIENT_SUB_NUMBERS_MASK
                   | MMCLIENT_PREF_LANG_MASK;

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_sim_register_ind,
               MMCLIENT_SIM_REGISTER_IND)(data->sim_handle, qti_mmclient_sim_ind_cb_fn_t, sim_valid_mask, sim);
    DBG("[%s] mmclient_sim_register_ind status=%d ", data->modemPath, status);

    if (status == MMCLIENT_FAILURE) {
        ofono_error("[%s] qti_get_sim_status: failed to call mmclient_sim_register ind function", data->modemPath);
        return FALSE;
    }
    return TRUE;
}


gboolean get_sim_handle_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_sim *sim = (struct ofono_sim *)retry_data->data;
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_ind_reg_retry_data;

    if (result == QTI_SUCCESS) {

        sim_ind_reg_retry_data = g_try_new0(struct qti_retry_data, 1);

        sim_ind_reg_retry_data->retries = &(data->sim_register_ind_cb_retries);
        sim_ind_reg_retry_data->maxRetries = MAX_SIM_REGISTER_CALLBACK_RETRIES;
        sim_ind_reg_retry_data->timeout = SIM_REGISTER_CALLBACK_RETRY_TIME_S;
        sim_ind_reg_retry_data->cb = qti_register_sim_ind_cb;
        sim_ind_reg_retry_data->func = qti_register_sim_ind;
        sim_ind_reg_retry_data->data = sim;
        snprintf(sim_ind_reg_retry_data->name, sizeof(sim_ind_reg_retry_data->name),
                "[%s] trying to register nad ind", data->modemPath);

        qti_retry_method_invoke(sim_ind_reg_retry_data);
    }
    else {

    }
    g_free(retry_data);
}


static gboolean qti_get_sim_handler(gpointer user_data)
{
    struct ofono_sim *sim = (struct ofono_sim *)user_data;
    struct sim_data *data = ofono_sim_get_data(sim);

    data->sim_handle = MMCLIENT_FUNC_INVOKE(qti_mmclient_sim_get_srvc_hndl,
        MMCLIENT_SIM_GET_SRVC_HNDL)(data->nad_handle, qti_mmclient_sim_cb_func_t, sim);

    if(data->sim_handle != NULL) {
        DBG("[%s] qti_sim_probe:  sim_handle=%p", data->modemPath, data->sim_handle);
        return TRUE;
    }
    else {
        ofono_error("[%s] qti_sim_probe: failed to get SIM handle", data->modemPath);
        return  FALSE;
    }
}


static gboolean qti_create_sim_handler(gpointer user_data)
{
    struct ofono_sim *sim = user_data;
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data *sim_retry_data;

    DBG("[%s] %s", data->modemPath, __func__);

    sim_retry_data = g_try_new0(struct qti_retry_data, 1);

    sim_retry_data->retries = &(data->sim_handle_retries);
    sim_retry_data->maxRetries = MAX_SIM_HANDLE_RETRIES;
    sim_retry_data->timeout = SIM_HANDLE_RETRY_TIME_S;
    sim_retry_data->cb = get_sim_handle_cb;
    sim_retry_data->func = qti_get_sim_handler;
    sim_retry_data->data = sim;
    snprintf(sim_retry_data->name, sizeof(sim_retry_data->name), "[%s] trying to get sim handler", data->modemPath);

    qti_retry_method_invoke(sim_retry_data);

    return FALSE;
}


static gboolean qti_sim_register(gpointer user)
{
    struct ofono_sim *sim = user;
    struct sim_data *data = ofono_sim_get_data(sim);
    DBG("[%s]", data->modemPath);
    ofono_sim_register(sim);

    g_idle_add(qti_create_sim_handler, sim);

    return FALSE;
}



static int qti_sim_probe(struct ofono_sim *sim,
                unsigned int vendor, void *user_data)
{
    struct sim_data *data = g_new0(struct sim_data, 1);
    struct qti_data *qti_data = user_data;
    data->modem = qti_data->modem;
    data->modemPath = ofono_modem_get_path(qti_data->modem);
    data->nad_handle = qti_data->nad_handle;
    DBG("[%s] qti_sim_probe:  nad_handle=%s", data->modemPath, data->nad_handle);

    ofono_sim_set_data(sim, data);
    g_idle_add(qti_sim_register, sim);
    DBG("[%s] qti_sim_probe ", data->modemPath);
    return 0;
}

static void qti_sim_remove(struct ofono_sim *sim)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    mmclient_status_t status;
    DBG("[%s] qti_sim_remove", data->modemPath);
    ofono_sim_set_data(sim, NULL);

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_sim_release_srvc_hndl, MMCLIENT_SIM_RELEASE_SRVC_HNDL)(data->sim_handle);

    if (status == MMCLIENT_FAILURE)
        ofono_error("[%s] qti_sim_remove: failed to release  SIM handle", data->modemPath);

    g_free(data);
}

static struct ofono_sim_driver driver = {
    .name                   = QTIMODEM,
    .probe                  = qti_sim_probe,
    .remove                 = qti_sim_remove,
    .read_imsi              = qti_read_imsi,
    .read_file_info         = qti_read_file_info,
    .read_file_transparent  = qti_read_file_transparent,
    .query_passwd_state     = qti_query_passwd_state,
    .query_pin_retries      = qti_query_pin_retries,
    .send_passwd            = qti_pin_send,
    .reset_passwd           = qti_pin_send_puk,
    .lock                   = qti_pin_enable,
};

void qti_sim_init(void)
{
    ofono_sim_driver_register(&driver);
}

void qti_sim_exit(void)
{
    ofono_sim_driver_unregister(&driver);
}
