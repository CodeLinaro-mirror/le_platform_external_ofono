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

struct sim_property_data
{
    struct ofono_sim *sim;
    mmclient_sim_properties_validity_mask_t mask;
    char field_name[128];
};

struct sim_info
{
    gboolean card_present;
    enum ofono_sim_password_type passwd_state;
    int retries[OFONO_SIM_PASSWORD_INVALID];
    char imsi[MMCLIENT_IMSI_LEN + 1];
    char mcc[MMCLIENT_MCC_LEN + 1];
    char mnc_length_data[4];
    char mnc[MMCLIENT_MNC_LEN + 1];
    char iccid[MMCLIENT_SIM_ICCID_LEN + 1];
    char spn[MMCLIENT_SIM_SPN_LEN + 2];

    mmclient_sim_properties_validity_mask_t validity_mask;
};

struct sim_data
{
    mmclient_nad_hndl_t nad_handle;
    mmclient_sim_hndl_t sim_handle;
    struct sim_info sim_info;
    const char *modemPath;
    int sim_handle_retries;
    int sim_register_ind_cb_retries;
    int sim_get_properties_retries;
};


static gboolean qti_check_card_present(struct sim_data *sd, mmclient_sim_availability_t sim_avail)
{
    gboolean changed = FALSE;
    gboolean new_status =
            (sim_avail == MMCLIENT_SIM_PRESENT)
            || (sim_avail == MMCLIENT_SIM_READY)
            || (sim_avail == MMCLIENT_SIM_LOCKED_OUT)
            || (sim_avail == MMCLIENT_SIM_RESETTING);

    if (sd->sim_info.card_present != new_status) {
        DBG("[%s] card present changed: %d=>%d", sd->modemPath, sd->sim_info.card_present, new_status);
        sd->sim_info.card_present = new_status;
        changed = TRUE;
    }
    else {
        changed = FALSE;
    }

    return changed;
}

static void qti_store_sim_properties(mmclient_sim_properties_t *sim_properties, struct sim_data *sd)
{
    if (sim_properties == NULL) {
        DBG("[%s] sim_properties is NULL", sd->modemPath);
        return;
    }

    DBG("[%s] validity_mask %08X", sd->modemPath, sim_properties->validity_mask);
    sd->sim_info.validity_mask = 0;

    if (sim_properties->validity_mask & MMCLIENT_SIM_CARD_PRESENT_MASK) {
        DBG("[%s] availability %d", sd->modemPath, sim_properties->availability);
        qti_check_card_present(sd, sim_properties->availability);
        sd->sim_info.validity_mask |= MMCLIENT_SIM_CARD_PRESENT_MASK;
    }

    if (sim_properties->validity_mask & MMCLIENT_SIM_IMSI_MASK) {
        DBG("[%s] imsi %s", sd->modemPath, sim_properties->imsi);
        strncpy(sd->sim_info.imsi, sim_properties->imsi, sizeof(sd->sim_info.imsi));
        sd->sim_info.validity_mask |= MMCLIENT_SIM_IMSI_MASK;
    }

    if (sim_properties->validity_mask & MMCLIENT_SIM_MCC_MASK) {
        DBG("[%s] mcc  %s", sd->modemPath, sim_properties->mcc);
        strncpy(sd->sim_info.mcc, sim_properties->mcc, sizeof(sd->sim_info.mcc));
        sd->sim_info.validity_mask |= MMCLIENT_SIM_MCC_MASK;
    }

    if (sim_properties->validity_mask & MMCLIENT_SIM_MNC_MASK) {
        DBG("[%s] mnc %s",sd->modemPath, sim_properties->mnc);
        strncpy(sd->sim_info.mnc,sim_properties->mnc, sizeof(sd->sim_info.mnc));
        sd->sim_info.mnc_length_data[3] = strlen(sd->sim_info.mnc);
        sd->sim_info.validity_mask |= MMCLIENT_SIM_MNC_MASK;
    }

    if (sim_properties->validity_mask & MMCLIENT_CARD_IDENTIFIER_MASK) {
        DBG("[%s] iccid %s", sd->modemPath, sim_properties->iccid);
        strncpy(sd->sim_info.iccid, sim_properties->iccid, sizeof(sd->sim_info.iccid));
        sd->sim_info.validity_mask |= MMCLIENT_CARD_IDENTIFIER_MASK;
    }

    if (sim_properties->validity_mask & MMCLIENT_SERVICE_PROVIDER_NAME_MASK) {
        DBG("[%s] spn %s", sd->modemPath, sim_properties->spn);
        snprintf(sd->sim_info.spn, sizeof(sd->sim_info.spn), " %s", sim_properties->spn);
        sd->sim_info.validity_mask |= MMCLIENT_SERVICE_PROVIDER_NAME_MASK;
    }

    if (strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "038") == 0 ||
        strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "090") == 0 ||
        strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "150") == 0 ||
        strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "410") == 0 ||
        strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "560") == 0 ||
        strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "680") == 0)
    {
        ofono_error("spn=A");
        snprintf(sd->sim_info.spn, sizeof(sd->sim_info.spn), " %s", "AT&T");
        sd->sim_info.validity_mask |= MMCLIENT_SERVICE_PROVIDER_NAME_MASK;
    }
    else if (strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "995") == 0 ||
             strcmp(sd->sim_info.mcc, "311") == 0 && strcmp(sd->sim_info.mnc, "480") == 0)
    {
        ofono_error("spn=V");
        snprintf(sd->sim_info.spn, sizeof(sd->sim_info.spn), " %s", "Verizon");
        sd->sim_info.validity_mask |= MMCLIENT_SERVICE_PROVIDER_NAME_MASK;
    }
    else if (strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "026") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "160") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "200") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "210") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "220") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "230") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "240") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "250") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "260") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "270") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "310") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "490") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "580") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "660") == 0 ||
             strcmp(sd->sim_info.mcc, "310") == 0 && strcmp(sd->sim_info.mnc, "800") == 0)
    {
        ofono_error("spn=T");
        snprintf(sd->sim_info.spn, sizeof(sd->sim_info.spn), " %s", "T-Mobile");
        sd->sim_info.validity_mask |= MMCLIENT_SERVICE_PROVIDER_NAME_MASK;
    }

    if (sim_properties->validity_mask & MMCLIENT_PIN_REQUIRED_MASK) {
        DBG("[%s] pin_req %04X", sd->modemPath, sim_properties->pin_req);

        if (sim_properties->pin_req == 0) { /* Ready */
            sd->sim_info.passwd_state = OFONO_SIM_PASSWORD_NONE;
        }
        else if ((sim_properties->pin_req & MMCLIENT_SIM_PIN1_REQ_MASK)
                || (sim_properties->pin_req & MMCLIENT_SIM_UNIV_PIN_REQ_MASK)
                ) { /* PUK1 or PUK for UPIN is required */
            sd->sim_info.passwd_state =  OFONO_SIM_PASSWORD_SIM_PIN;
        }
        else if (sim_properties->pin_req & MMCLIENT_SIM_PUK1_REQ_MASK) {
            /* PIN1 or UPIN is required */
            sd->sim_info.passwd_state = OFONO_SIM_PASSWORD_SIM_PUK;
        }
        else {
            sd->sim_info.passwd_state = OFONO_SIM_PASSWORD_INVALID;
        }

        sd->sim_info.validity_mask |= MMCLIENT_PIN_REQUIRED_MASK;
    }

    if (sim_properties->validity_mask & MMCLIENT_SIM_RETRIES_MASK) {
        sd->sim_info.retries[OFONO_SIM_PASSWORD_SIM_PIN] = sim_properties->pin_retries.pin1_retries;
        sd->sim_info.retries[OFONO_SIM_PASSWORD_SIM_PUK] = sim_properties->pin_retries.puk1_retries;

        sd->sim_info.retries[OFONO_SIM_PASSWORD_SIM_PIN2] = sim_properties->pin_retries.pin2_retries;
        sd->sim_info.retries[OFONO_SIM_PASSWORD_SIM_PUK2] = sim_properties->pin_retries.puk2_retries;

        sd->sim_info.validity_mask |= MMCLIENT_SIM_RETRIES_MASK;
    }
}


static gboolean qti_retrive_sim_properties(gpointer user_data)
{
    struct ofono_sim *sim = (struct ofono_sim *)user_data;
    struct sim_data *data = ofono_sim_get_data(sim);
    mmclient_status_t status;
    mmclient_sim_properties_t sim_properties;

    DBG("[%s]", data->modemPath);

    status = mmclient_sim_get_properties(data->sim_handle, &sim_properties);
    DBG("[%s] mmclient_sim_get_properties status=%d ", data->modemPath, status);
    if (status == MMCLIENT_FAILURE) {
        ofono_error("[%s] qti_get_sim_status: failed to calling mmclient_sim_get_properties", data->modemPath);
        return FALSE;
    }

    DBG("[%s] Succeeded calling mmclient_sim_get_properties", data->modemPath);
    qti_store_sim_properties(&sim_properties, data);

    return TRUE;

}


static gboolean qti_read_sim_property(gpointer user_data)
{
    struct sim_property_data *prop_data = (struct sim_property_data *)user_data;
    struct ofono_sim *sim = prop_data->sim;

    struct sim_data *sim_data = ofono_sim_get_data(sim);
    gboolean retval;


    if (prop_data->mask == 0) {
        DBG("[%s] %s: %s data not supported", sim_data->modemPath, __func__, prop_data->field_name);
        return TRUE;
    }

    retval = qti_retrive_sim_properties(sim);
    if (retval == FALSE) {
        ofono_error("[%s] %s: failed to read %s data", sim_data->modemPath, __func__, prop_data->field_name);
        return FALSE;
    }

    retval = (sim_data->sim_info.validity_mask & prop_data->mask) != 0;
    if (retval) {
        DBG("[%s] %s: %s data exists", sim_data->modemPath, __func__, prop_data->field_name);
    }
    else {
        ofono_error("[%s] %s: failed to read %s data", sim_data->modemPath, __func__, prop_data->field_name);
    }
    return retval;
}


static gboolean qti_read_imsi_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct sim_property_data* property_data = (struct sim_property_data*)retry_data->data;
    struct ofono_sim *sim = property_data->sim;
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

    g_free(property_data);
    g_free(retry_data);
}

#define MAX_GET_SIM_PROPERTIES_RETRIES 5
#define GET_SIM_PROPERTIES_RETRY_TIME_S 10

static void qti_read_imsi(struct ofono_sim *sim, ofono_sim_imsi_cb_t cb, void *user_data)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_imsi_retry_data = NULL;
    struct sim_property_data* property_data = NULL;

    DBG("[%s] %s", data->modemPath, __func__);

    sim_imsi_retry_data = g_try_new0(struct qti_retry_data, 1);

    sim_imsi_retry_data->retries = &(data->sim_get_properties_retries);
    sim_imsi_retry_data->maxRetries = MAX_GET_SIM_PROPERTIES_RETRIES;
    sim_imsi_retry_data->timeout = GET_SIM_PROPERTIES_RETRY_TIME_S;
    sim_imsi_retry_data->func = qti_read_sim_property;
    sim_imsi_retry_data->cb = qti_read_imsi_cb;

    property_data = g_try_new0(struct sim_property_data, 1);
    property_data->sim = sim;
    property_data->mask = MMCLIENT_SIM_IMSI_MASK;
    snprintf(property_data->field_name, sizeof(property_data->field_name), "%s", "IMSI");
    sim_imsi_retry_data->data = property_data;

    sim_imsi_retry_data->user_cb = cb;
    sim_imsi_retry_data->user_data = user_data;
    snprintf(sim_imsi_retry_data->name, sizeof(sim_imsi_retry_data->name),
            "[%s] trying to get sim imsi", data->modemPath);

    qti_retry_method_invoke(sim_imsi_retry_data);

}


static gboolean qti_read_sim_property_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct sim_property_data* property_data = (struct sim_property_data*)retry_data->data;
    struct ofono_sim *sim = property_data->sim;
    struct sim_data *sd = ofono_sim_get_data(sim);
    ofono_sim_file_info_cb_t cb = retry_data->user_cb;

    long len = -1;
    enum ofono_sim_file_structure file_structure = OFONO_SIM_FILE_STRUCTURE_TRANSPARENT;
    unsigned char access[3] = { 0x00, 0x00, 0x00 };

    if (result != QTI_SUCCESS) {
        ofono_error("[%s] %s: failed to read %s data", sd->modemPath, __func__, property_data->field_name);
        CALLBACK_WITH_FAILURE(cb, -1, -1, -1, NULL, 0, retry_data->user_data);
        goto finish;
    }

    switch (property_data->mask)
    {
    case MMCLIENT_SERVICE_PROVIDER_NAME_MASK:

        DBG("[%s] [%s] %s success", sd->modemPath, __func__, property_data->field_name);
        len = strlen(sd->sim_info.spn);
        break;

    case MMCLIENT_SIM_MCC_MASK:

        DBG("[%s] [%s] %s success", sd->modemPath, __func__, property_data->field_name);
        len = sizeof(sd->sim_info.mnc_length_data);
        break;

    case MMCLIENT_CARD_IDENTIFIER_MASK:

        DBG("[%s] [%s] %s success", sd->modemPath, __func__, property_data->field_name);
        len = strlen(sd->sim_info.iccid) / 2;
        break;

/* wait for modem manager
    case MMCLIENT_PREF_LANG_MASK:
        DBG("[%s] [%s] %s success", sim_data->modemPath, __func__);
        len = strlen(sim_data->sim_info.iccid);
        CALLBACK_WITH_SUCCESS(cb, len, file_structure, 0, access, EF_STATUS_VALID, data);
        break;
*/

    }

    if (len >= 0) {
        CALLBACK_WITH_SUCCESS(cb, len, file_structure, 0, access, EF_STATUS_VALID, retry_data->user_data);
    }
    else {
        CALLBACK_WITH_FAILURE(cb, len, -1, -1, NULL, 0, retry_data->user_data);
    }

finish:
    g_free(property_data);
    g_free(retry_data);
}


static void qti_read_file_info(struct ofono_sim *sim, int fileid,
                                const unsigned char *path,
                                unsigned int path_len,
                                ofono_sim_file_info_cb_t cb, void *user_data)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_property_retry_data;
    struct sim_property_data* property_data = NULL;

    sim_property_retry_data = g_try_new0(struct qti_retry_data, 1);

    sim_property_retry_data->retries = &(data->sim_get_properties_retries);
    sim_property_retry_data->maxRetries = MAX_GET_SIM_PROPERTIES_RETRIES;
    sim_property_retry_data->timeout = GET_SIM_PROPERTIES_RETRY_TIME_S;
    sim_property_retry_data->func = qti_read_sim_property;
    sim_property_retry_data->cb = qti_read_sim_property_cb;

    property_data = g_try_new0(struct sim_property_data, 1);
    property_data->sim = sim;

    switch (fileid)
    {
    case SIM_EFSPN_FILEID:
        property_data->mask = MMCLIENT_SERVICE_PROVIDER_NAME_MASK;
        snprintf(property_data->field_name, sizeof(property_data->field_name), "%s", "SIM_EFSPN_FILEID");
        break;

    case SIM_EFAD_FILEID:
        property_data->mask = MMCLIENT_SIM_MCC_MASK;
        snprintf(property_data->field_name, sizeof(property_data->field_name), "%s", "SIM_EFAD_FILEID");
        break;

    case SIM_EF_ICCID_FILEID:
        property_data->mask = MMCLIENT_CARD_IDENTIFIER_MASK;
        snprintf(property_data->field_name, sizeof(property_data->field_name), "%s", "SIM_EF_ICCID_FILEID");
        break;

/*  wait for modem manager
    case SIM_EFPL_FILEID:
        break;
*/
    default:
        snprintf(property_data->field_name, sizeof(property_data->field_name), "%04X", fileid);
        break;
    }

    sim_property_retry_data->data = property_data;

    sim_property_retry_data->user_cb = cb;
    sim_property_retry_data->user_data = user_data;
    snprintf(sim_property_retry_data->name, sizeof(sim_property_retry_data->name),
            "[%s] trying to get sim fileid: %04x", data->modemPath, fileid);

    qti_retry_method_invoke(sim_property_retry_data);

}

static void qti_read_file_transparent(struct ofono_sim *sim, int fileid,
                int start, int length,
                const unsigned char *path,
                unsigned int path_len,
                ofono_sim_read_cb_t cb, void *data)
{
    struct sim_data *sim_data = ofono_sim_get_data(sim);
    DBG("[%s] [%s] fileid: %04X", sim_data->modemPath, __func__, fileid);
    unsigned char iccid_buf[10], high, low;
    int i, len;

    switch (fileid) {
    case SIM_EFSPN_FILEID:

        DBG("[%s] [%s] SIM_EFSPN_FILEID success, spn: %s", sim_data->modemPath, __func__, sim_data->sim_info.spn);
        CALLBACK_WITH_SUCCESS(cb, sim_data->sim_info.spn, strlen(sim_data->sim_info.spn), data);
        break;

    case SIM_EFAD_FILEID:

        DBG("[%s] [%s] SIM_EFAD_FILEID success", sim_data->modemPath, __func__);
        for (i = 0; i < sizeof(sim_data->sim_info.mnc_length_data); i ++) {
            DBG("[%s] [%s] mnc_length_data[%d]=%02X", sim_data->modemPath, __func__, i, sim_data->sim_info.mnc_length_data[i]);
        }
        CALLBACK_WITH_SUCCESS(cb, sim_data->sim_info.mnc_length_data, sizeof(sim_data->sim_info.mnc_length_data), data);
        break;

    case SIM_EF_ICCID_FILEID:

        DBG("[%s] [%s] SIM_EF_ICCID_FILEID success. iccid: %s", sim_data->modemPath, __func__, sim_data->sim_info.iccid);

        len = strlen(sim_data->sim_info.iccid) / 2;
        for (i = 0; i < len; i ++) {
            low = (unsigned char)(sim_data->sim_info.iccid[i * 2]) & 0x0F;
            high = (unsigned char)(sim_data->sim_info.iccid[i * 2 + 1]) << 4;
            iccid_buf[i] = low | high;
        }

        for (i = 0; i < sizeof(iccid_buf); i ++) {
            DBG("[%s] [%s] iccid_buf[%d]=%02X", sim_data->modemPath, __func__, i, iccid_buf[i]);
        }
        CALLBACK_WITH_SUCCESS(cb, iccid_buf, len, data);
        break;

/* wait for modem manager
    case SIM_EFPL_FILEID:

        DBG("[%s] [%s] SIM_EFPL_FILEID success", sim_data->modemPath, __func__);
        CALLBACK_WITH_SUCCESS(cb, sim_data->sim_info.iccid, sizeof(sim_data->sim_info.iccid), data);
        break;
*/

    default:
        CALLBACK_WITH_FAILURE(cb, NULL, 0, data);
        break;
    }

}

static gboolean qti_query_pin_retries_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct sim_property_data* property_data = (struct sim_property_data*)retry_data->data;
    struct ofono_sim *sim = property_data->sim;
    struct sim_data *sd = ofono_sim_get_data(sim);
    ofono_sim_pin_retries_cb_t cb = retry_data->user_cb;
    int i;

    if (result != QTI_SUCCESS || sd->sim_info.passwd_state == OFONO_SIM_PASSWORD_INVALID) {
        ofono_error("[%s] %s: failed to read %s data", sd->modemPath, __func__, property_data->field_name);
        CALLBACK_WITH_FAILURE(cb, NULL, retry_data->user_data);
    }
    else {
        DBG("[%s] %s: success read %s data", sd->modemPath, __func__, property_data->field_name);

        for (i = 0; i < OFONO_SIM_PASSWORD_INVALID; i ++) {
            DBG("[%s] %s: pin_retries[%d]=%d", sd->modemPath, __func__, i, sd->sim_info.retries[i]);
        }

        CALLBACK_WITH_SUCCESS(cb, sd->sim_info.retries, retry_data->user_data);
    }

    g_free(property_data);
    g_free(retry_data);
}

static void qti_query_pin_retries(struct ofono_sim *sim, ofono_sim_pin_retries_cb_t cb, void *user_data)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_property_retry_data = NULL;
    struct sim_property_data* property_data = NULL;

    DBG("[%s] %s", data->modemPath, __func__);

    sim_property_retry_data = g_try_new0(struct qti_retry_data, 1);

    sim_property_retry_data->retries = &(data->sim_get_properties_retries);
    sim_property_retry_data->maxRetries = MAX_GET_SIM_PROPERTIES_RETRIES;
    sim_property_retry_data->timeout = GET_SIM_PROPERTIES_RETRY_TIME_S;
    sim_property_retry_data->func = qti_read_sim_property;
    sim_property_retry_data->cb = qti_query_pin_retries_cb;

    property_data = g_try_new0(struct sim_property_data, 1);
    property_data->sim = sim;
    property_data->mask = MMCLIENT_SIM_RETRIES_MASK;
    snprintf(property_data->field_name, sizeof(property_data->field_name), "%s", "Pin Retries");
    sim_property_retry_data->data = property_data;

    sim_property_retry_data->user_cb = cb;
    sim_property_retry_data->user_data = user_data;
    snprintf(sim_property_retry_data->name, sizeof(sim_property_retry_data->name),
            "[%s] trying to get pin retries", data->modemPath);

    qti_retry_method_invoke(sim_property_retry_data);
}

static gboolean qti_query_password_state_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct sim_property_data* property_data = (struct sim_property_data*)retry_data->data;
    struct ofono_sim *sim = property_data->sim;
    struct sim_data *sd = ofono_sim_get_data(sim);
    ofono_sim_passwd_cb_t cb = retry_data->user_cb;

    if (result != QTI_SUCCESS || sd->sim_info.passwd_state == OFONO_SIM_PASSWORD_INVALID) {
        ofono_error("[%s] %s: failed to read %s data", sd->modemPath, __func__, property_data->field_name);
        CALLBACK_WITH_FAILURE(cb, -1, retry_data->user_data);
    }
    else {
        DBG("[%s] %s: success read %s data password state: %d", sd->modemPath, __func__, property_data->field_name, sd->sim_info.passwd_state);
        CALLBACK_WITH_SUCCESS(cb,  sd->sim_info.passwd_state, retry_data->user_data);
    }

    g_free(property_data);
    g_free(retry_data);
}


static void qti_query_passwd_state(struct ofono_sim *sim,ofono_sim_passwd_cb_t cb, void *user_data)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_property_retry_data = NULL;
    struct sim_property_data* property_data = NULL;

    DBG("[%s] %s", data->modemPath, __func__);

    sim_property_retry_data = g_try_new0(struct qti_retry_data, 1);

    sim_property_retry_data->retries = &(data->sim_get_properties_retries);
    sim_property_retry_data->maxRetries = MAX_GET_SIM_PROPERTIES_RETRIES;
    sim_property_retry_data->timeout = GET_SIM_PROPERTIES_RETRY_TIME_S;
    sim_property_retry_data->func = qti_read_sim_property;
    sim_property_retry_data->cb = qti_query_password_state_cb;

    property_data = g_try_new0(struct sim_property_data, 1);
    property_data->sim = sim;
    property_data->mask = MMCLIENT_PIN_REQUIRED_MASK;
    snprintf(property_data->field_name, sizeof(property_data->field_name), "%s", "Password State");
    sim_property_retry_data->data = property_data;

    sim_property_retry_data->user_cb = cb;
    sim_property_retry_data->user_data = user_data;
    snprintf(sim_property_retry_data->name, sizeof(sim_property_retry_data->name),
            "[%s] trying to get password state", data->modemPath);

    qti_retry_method_invoke(sim_property_retry_data);
}


static void qti_pin_send(struct ofono_sim * sim, const char * passwd, ofono_sim_lock_unlock_cb_t cb, void * data)
{
    struct sim_data *sd = ofono_sim_get_data(sim);
    mmclient_sim_enter_pin_info_t enter_pin_info;
    mmclient_status_t status;

    DBG("[%s] %s", sd->modemPath, __func__);

    memset(&enter_pin_info, 0, sizeof(enter_pin_info));

    enter_pin_info.type = UIM_PIN_ID_1;
    enter_pin_info.pin_len = strlen(passwd);
    strncpy(enter_pin_info.pin, passwd, sizeof(enter_pin_info.pin));

    status = mmclient_sim_enter_pin(sd->sim_handle, &enter_pin_info);
    DBG("[%s] %s status: %d", sd->modemPath, __func__, status);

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
    mmclient_sim_reset_pin_info_t reset_pin_info;
    mmclient_status_t status;

    DBG("[%s] %s", sd->modemPath, __func__);

    memset(&reset_pin_info, 0, sizeof(reset_pin_info));

    reset_pin_info.type = UIM_PIN_ID_1;
    reset_pin_info.puk_len = strlen(puk);
    strncpy(reset_pin_info.puk, puk, sizeof(reset_pin_info.puk));
    reset_pin_info.new_pin_len = strlen(passwd);
    strncpy(reset_pin_info.new_pin, passwd, sizeof(reset_pin_info.new_pin));

    status = mmclient_sim_reset_pin(sd->sim_handle, &reset_pin_info);
    DBG("[%s] %s status: %d", sd->modemPath, __func__, status);

    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, data);
    else
        CALLBACK_WITH_FAILURE(cb, data);
}

static void qti_pin_change(struct ofono_sim *sim,
            enum ofono_sim_password_type passwd_type,
            const char *old_passwd, const char *new_passwd,
            ofono_sim_lock_unlock_cb_t cb, void *data)
{
    struct sim_data *sd = ofono_sim_get_data(sim);
    mmclient_sim_change_pin_info_t change_pin_info;
    mmclient_status_t status;

    DBG("[%s] %s", sd->modemPath, __func__);

    memset(&change_pin_info, 0, sizeof(change_pin_info));

    switch (passwd_type) {
    case OFONO_SIM_PASSWORD_SIM_PIN:
        change_pin_info.type = UIM_PIN_ID_1;
        break;
    case OFONO_SIM_PASSWORD_SIM_PIN2:
        change_pin_info.type = UIM_PIN_ID_2;
        break;
    default:
        CALLBACK_WITH_FAILURE(cb, data);
        return;
    };

    change_pin_info.old_pin_len = strlen(old_passwd);
    strncpy(change_pin_info.old_pin, old_passwd, sizeof(change_pin_info.old_pin));
    change_pin_info.new_pin_len = strlen(new_passwd);
    strncpy(change_pin_info.new_pin, new_passwd, sizeof(change_pin_info.new_pin));

    status = mmclient_sim_change_pin(sd->sim_handle, &change_pin_info);
    DBG("[%s] %s status: %d", sd->modemPath, __func__, status);

    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, data);
    else
        CALLBACK_WITH_FAILURE(cb, data);
}


static const int const clck_cpwd_fac[] = {
    [OFONO_SIM_PASSWORD_SIM_PIN] = UIM_PIN_ID_1,
    [OFONO_SIM_PASSWORD_SIM_PIN2] = UIM_PIN_ID_2,
    [OFONO_SIM_PASSWORD_PHSIM_PIN] = -1,
    [OFONO_SIM_PASSWORD_PHFSIM_PIN] = -1,
    [OFONO_SIM_PASSWORD_PHNET_PIN] = -1,
    [OFONO_SIM_PASSWORD_PHNETSUB_PIN] = -1,
    [OFONO_SIM_PASSWORD_PHSP_PIN] = -1,
    [OFONO_SIM_PASSWORD_PHCORP_PIN] = -1,
};


static void qti_pin_enable(struct ofono_sim *sim,
                enum ofono_sim_password_type passwd_type,
                int enable, const char *passwd,
                ofono_sim_lock_unlock_cb_t cb, void *data)
{
    struct sim_data *sd = ofono_sim_get_data(sim);
    mmclient_sim_lock_pin_info_t lock_pin_info;
    mmclient_status_t status;

    DBG("[%s] %s", sd->modemPath, __func__);

    lock_pin_info.pin_operation = enable ? UIM_PIN_OPERATION_ENABLE : UIM_PIN_OPERATION_DISABLE;
    lock_pin_info.type = clck_cpwd_fac[passwd_type];
    lock_pin_info.pin_len = strlen(passwd);
    strncpy(lock_pin_info.pin, passwd, sizeof(lock_pin_info.pin));

    status = mmclient_sim_set_pin_protection(sd->sim_handle, &lock_pin_info);
    DBG("[%s] %s status: %d", sd->modemPath, __func__, status);

    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, data);
    else
        CALLBACK_WITH_FAILURE(cb, data);
}


static void qti_sim_inserted_notify(struct ofono_sim *sim)
{
    struct sim_data *sd = ofono_sim_get_data(sim);

    if (sd->sim_info.card_present) {
        ofono_info("[%s] SIM card is present !", sd->modemPath);
        ofono_sim_inserted_notify(sim, TRUE);
    }
    else {
        ofono_info("[%s] SIM card is absent !", sd->modemPath);
        ofono_sim_inserted_notify(sim, FALSE);
    }
}

static void qti_mmclient_sim_cb_func_t(mmclient_sim_availability_t sim_avail, void* user_data)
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
    if (qti_check_card_present(sd, sim_avail)) {
        qti_sim_inserted_notify(sim);
    }
}

static gboolean qti_get_sim_properties_updates_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_sim *sim = (struct ofono_sim *)retry_data->data;
    struct sim_data *data = ofono_sim_get_data(sim);

    if (result == QTI_SUCCESS) {
        DBG("[%s] sim properties update success", data->modemPath);

        if (data->sim_info.card_present) {
            __ofono_sim_recheck_pin(sim);
        }
    }
    else {
        DBG("[%s] sim properties update fails", data->modemPath);
    }

    g_free(retry_data);
}

static gboolean qti_get_sim_properties_updates(gpointer user_data)
{
    struct ofono_sim *sim = (struct ofono_sim *)user_data;
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_update_retry_data;

    sim_update_retry_data = g_try_new0(struct qti_retry_data, 1);
    sim_update_retry_data->retries = &(data->sim_get_properties_retries);
    sim_update_retry_data->maxRetries = MAX_GET_SIM_PROPERTIES_RETRIES;
    sim_update_retry_data->timeout = GET_SIM_PROPERTIES_RETRY_TIME_S;
    sim_update_retry_data->func = qti_retrive_sim_properties;
    sim_update_retry_data->cb = qti_get_sim_properties_updates_cb;
    sim_update_retry_data->data = sim;
    snprintf(sim_update_retry_data->name, sizeof(sim_update_retry_data->name),
            "[%s] trying to get sim properties updates", data->modemPath);

    qti_retry_method_invoke(sim_update_retry_data);

    return FALSE;
}


static void qti_mmclient_sim_ind_cb_fn_t(mmclient_sim_properties_t *sim_properties, void *user_data)
{
    struct ofono_sim *sim;
    struct sim_data *sd;
    bool is_prop_changed = false;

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

    DBG("[%s] qti_mmclient_sim_ind_cb_fn_t: validity_mask %08X", sd->modemPath,
                        sim_properties->validity_mask);

    if (sim_properties->validity_mask & MMCLIENT_SIM_CARD_PRESENT_MASK) {
        qti_mmclient_sim_cb_func_t(sim_properties->availability, sim);
    }

    is_prop_changed = (sim_properties->validity_mask
                    & (~MMCLIENT_SIM_CARD_PRESENT_MASK)) != 0;
    DBG("[%s] qti_mmclient_sim_ind_cb_fn_t: prop changed: %d", sd->modemPath,
                        is_prop_changed);

    if (sd->sim_info.card_present && is_prop_changed) {
        g_idle_add(qti_get_sim_properties_updates, sim);
    }
}


static gboolean qti_get_sim_status_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct ofono_sim *sim = (struct ofono_sim *)retry_data->data;
    struct sim_data *data = ofono_sim_get_data(sim);

    if (result == QTI_SUCCESS) {
        DBG("[%s] sim card present=%d", data->modemPath, data->sim_info.card_present);
        qti_sim_inserted_notify(sim);
    }
    else {

    }

    g_free(retry_data);
}

static gboolean qti_register_sim_ind_cb(int result, gpointer user_data)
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
                    | MMCLIENT_PIN_REQUIRED_MASK
                    | MMCLIENT_SIM_RETRIES_MASK;

    status = mmclient_sim_register_ind(data->sim_handle, qti_mmclient_sim_ind_cb_fn_t, sim_valid_mask, sim);
    DBG("[%s] mmclient_sim_register_ind status=%d ", data->modemPath, status);

    if (status == MMCLIENT_FAILURE) {
        ofono_error("[%s] qti_get_sim_status: failed to call mmclient_sim_register ind function", data->modemPath);
        return FALSE;
    }
    return TRUE;
}

#define MAX_SIM_REGISTER_CALLBACK_RETRIES 5
#define SIM_REGISTER_CALLBACK_RETRY_TIME_S 5

static gboolean get_sim_handle_cb(int result, gpointer user_data)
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

    data->sim_handle = mmclient_sim_get_srvc_hndl(data->nad_handle, qti_mmclient_sim_cb_func_t, sim);

    if(data->sim_handle != NULL) {
        DBG("[%s] qti_sim_probe: data_handl=%s sim_handle=%s", data->modemPath, data->nad_handle, data->sim_handle);
        return TRUE;
    }
    else {
        ofono_error("[%s] qti_sim_probe: failed to get SIM handle", data->modemPath);
        return  FALSE;
    }
}

#define MAX_SIM_HANDLE_RETRIES 20
#define SIM_HANDLE_RETRY_TIME_S 5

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
    int i;

    data->modemPath = ofono_modem_get_path(qti_data->modem);
    data->nad_handle = qti_data->nad_handle;

    DBG("[%s] qti_sim_probe:  nad_handle=%s", data->modemPath, data->nad_handle);

    data->sim_info.passwd_state = OFONO_SIM_PASSWORD_INVALID;
    for (i = 0; i < OFONO_SIM_PASSWORD_INVALID; i++)
        data->sim_info.retries[i] = -1;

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

    status = mmclient_sim_release_srvc_hndl(data->sim_handle);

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
    .change_passwd          = qti_pin_change,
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
