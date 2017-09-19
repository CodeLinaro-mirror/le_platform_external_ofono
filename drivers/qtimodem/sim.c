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
#include <plugins/mbpi.h>
#include "qtimodem.h"
#include "simutil.h"
#include <time.h>

#define EF_STATUS_INVALIDATED 0
#define EF_STATUS_VALID 1
#define MAX_GET_SIM_PROPERTIES_RETRIES 5
#define GET_SIM_PROPERTIES_RETRY_TIME_S 10
#define MAX_SIM_HANDLE_RETRIES 20
#define SIM_HANDLE_RETRY_TIME_S 5
#define MAX_AID_LEN 30
struct sim_property_data
{
    struct ofono_sim *sim;
    mmclient_sim_properties_validity_mask_t mask;
    char field_name[128];
    unsigned int sim_file_start;
    unsigned int sim_file_record;
    unsigned int sim_file_length;
    mmclient_sim_file_info_t  sim_file_info;
    mmclient_sim_file_attributes_t  sim_file_attributes;
    mmclient_sim_record_content_t   sim_record_content;
    mmclient_sim_transparent_content_t sim_transparent_content;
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
    mmclient_sim_app_type_t   app_type;
    uint32_t    aid_len; /* App ID Length - to determine 2g or 3g card*/
    struct sim_info sim_info;
    const char *modemPath;
    int sim_handle_retries;
    int sim_register_ind_cb_retries;
    int sim_get_properties_retries;

    guint sim_properties_update_src_id;
    guint sim_register_src_id;
    guint sim_handle_src_id;
    GSList* retry_data_list;
};

static GRecMutex lock;
static GHashTable* hash_sim;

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
    GError *error = NULL;
    char *provider_name;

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

    if ((sim_properties->spn[0] == '\0') &&
    		(sim_properties->mcc[0] != '\0') && (sim_properties->mnc[0] != '\0')) {
        provider_name = mbpi_lookup_provider_name(sim_properties->mcc, sim_properties->mnc,&error);
        if (provider_name == NULL) {
            if (error != NULL) {
                ofono_error("Lookup failed: %s", error->message);
                g_error_free(error);
            } else
                ofono_error("Provider Name Not found\n");
        } else {
            snprintf(sd->sim_info.spn, sizeof(sd->sim_info.spn), " %s", provider_name);
            sd->sim_info.validity_mask |= MMCLIENT_SERVICE_PROVIDER_NAME_MASK;
            DBG("[%s] provider_name %s. spn %s", sd->modemPath, provider_name, sd->sim_info.spn);
            g_free(provider_name);
        }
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
    sd->app_type = sim_properties->app_type;
    DBG("[%s] app_type: %d", sd->modemPath, sim_properties->app_type);
    sd->aid_len = sim_properties->aid_len;
    DBG("[%s] aid_len: %d", sd->modemPath, sim_properties->aid_len);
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

    retry_data->retry_src_id = 0;
    sd->retry_data_list = qti_retry_data_list_remove(sd->modemPath, sd->retry_data_list, retry_data);
}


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

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                        data->retry_data_list, sim_imsi_retry_data);
    qti_retry_method_invoke(sim_imsi_retry_data);

}

static void create_fileid_data(struct ofono_sim *sim, int fileid,
                    uint8_t *sim_path,
                    unsigned int *path_len)
{
    const unsigned char path[3][4] = {
                            {0x3F, 0x00, 0x7F, 0x20}, /* DF GSM        */
                            {0x3F, 0x00, 0x7F, 0x25}, /* DF CDMA       */
                            {0x3F, 0x00, 0x7F, 0xFF}  /* ADF USIM/CSIM */
                                };

    struct sim_data *sd = ofono_sim_get_data(sim);

    /* Set the path based on the app type and aid_len (aid len is 0 for 2G) */
    if (sd->aid_len == 0) { /* 2G Case*/

        if (sd->app_type == MMCLIENT_SIM_APP_TYPE_SIM)
            /* If SIM App is present we always fetch IMSI from DF GSM */
            memcpy(sim_path, path[0], sizeof(path[0]));

        else if(sd->app_type == MMCLIENT_SIM_APP_TYPE_USIM)
        /* If RUIM app is the only one present (& no SIM App), we fetch IMSI_M from DF CDMA */
            memcpy(sim_path, path[1], sizeof(path[1]));

        else
            DBG("[%s] %s: Can not support the app type: %02x ", sd->modemPath, __func__, sd->app_type);

    } else if (sd->aid_len < MAX_AID_LEN) { /* 3G case */
        memcpy(sim_path, path[2], sizeof(path[2]));
    } else
        DBG("[%s] %s: error aid len: %d ", sd->modemPath, __func__, sd->aid_len);

    *path_len = 4;

    if (fileid == SIM_EF_ICCID_FILEID)
        *path_len = 2;

    DBG("[%s] %s : file id: %04x  path_len:%d ", sd->modemPath, __func__, fileid, *path_len);

}

static gboolean qti_read_sim_attributes_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct sim_property_data* property_data = (struct sim_property_data*)retry_data->data;
    struct ofono_sim *sim = property_data->sim;
    struct sim_data *sd = ofono_sim_get_data(sim);
    ofono_sim_file_info_cb_t cb = retry_data->user_cb;

    unsigned int  file_len = -1;
    unsigned int  file_id = property_data->sim_file_attributes.file_id;
    unsigned int  rec_len = -1;
    unsigned int  rec_count = -1;

    enum ofono_sim_file_structure file_structure  ;
    unsigned char access[3] = { 0x00, 0x00, 0x00 };
    unsigned char file_valid = property_data->sim_file_attributes.file_attributes_valid;
    mmclient_sim_file_type_t file_type;

    if (file_valid) {
            file_type = property_data->sim_file_attributes.file_type;
            file_len  = property_data->sim_file_attributes.file_size;
            rec_len   = property_data->sim_file_attributes.rec_size;
            rec_count = property_data->sim_file_attributes.rec_count;
    }

    DBG("[%s] %s: file_valid: %d  file_id :%04x  file_type:%d", sd->modemPath, __func__, file_valid, file_id, file_type);
    DBG("[%s] %s: file_len: %d rec_len :%d rec_count:%d", sd->modemPath, __func__, file_len, rec_len, rec_count);

    if (!file_valid ||(file_len < 0) || (result != QTI_SUCCESS))  {
        ofono_error("[%s] %s: failed to read %04x data", sd->modemPath, __func__, property_data->sim_file_info.file_id);
        CALLBACK_WITH_FAILURE(cb, -1, -1, -1, NULL, EF_STATUS_INVALIDATED, retry_data->user_data);
        goto finish;
    }

    switch (file_type) {
    case MMCLIENT_SIM_FILE_TYPE_TRANSPARENT:
        file_structure = OFONO_SIM_FILE_STRUCTURE_TRANSPARENT;
        break;
    case MMCLIENT_SIM_FILE_TYPE_CYCLIC:
        file_structure = OFONO_SIM_FILE_STRUCTURE_CYCLIC;
        break;
    case MMCLIENT_SIM_FILE_TYPE_LINEAR_FIXED:
        file_structure = OFONO_SIM_FILE_STRUCTURE_FIXED;
        }

    CALLBACK_WITH_SUCCESS(cb, file_len, file_structure, rec_len, access, EF_STATUS_VALID, retry_data->user_data);

finish:
    g_free(property_data);
    retry_data->retry_src_id = 0;
    sd->retry_data_list = qti_retry_data_list_remove(sd->modemPath, sd->retry_data_list, retry_data);
}

static gboolean qti_read_sim_attributes(gpointer user_data)
{
    struct sim_property_data *prop_data = (struct sim_property_data *)user_data;
    struct ofono_sim *sim = prop_data->sim;
    struct sim_data *sim_data = ofono_sim_get_data(sim);
    mmclient_status_t status;

    if (prop_data->sim_file_info.file_id == SIM_EFSPN_FILEID) {
        DBG("[%s] %s read SPN field", sim_data->modemPath, __func__);
    	prop_data->mask = MMCLIENT_SERVICE_PROVIDER_NAME_MASK;
    	if (qti_read_sim_property(user_data) == TRUE) {
    		prop_data->sim_file_attributes.file_attributes_valid = TRUE;
    		prop_data->sim_file_attributes.file_type = MMCLIENT_SIM_FILE_TYPE_TRANSPARENT;
    		prop_data->sim_file_attributes.file_size = strlen(sim_data->sim_info.spn);
            prop_data->sim_file_attributes.rec_size = 0;
            prop_data->sim_file_attributes.rec_count = 0;
            DBG("[%s] %s read SPN field length %d", sim_data->modemPath, __func__, prop_data->sim_file_attributes.file_size);
    	}
    	else {
			ofono_error("[%s] %s: failed to read property data %04x data", sim_data->modemPath, __func__, prop_data->sim_file_info.file_id);
			return FALSE;
    	}
    }
    else {
		status = mmclient_sim_get_file_attributes(sim_data->sim_handle, &(prop_data->sim_file_info),&(prop_data->sim_file_attributes));
		if (status == MMCLIENT_FAILURE) {
			ofono_error("[%s] %s: failed to read %04x data", sim_data->modemPath, __func__, prop_data->sim_file_info.file_id);
			return FALSE;
		}
    }

    DBG("[%s] %s called success: file id: %04x ", sim_data->modemPath, __func__, prop_data->sim_file_info.file_id);
    return TRUE;

}


static void qti_read_file_info(struct ofono_sim *sim, int fileid,
                                const unsigned char *path,
                                unsigned int path_len,
                                ofono_sim_file_info_cb_t cb, void *user_data)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_property_retry_data;
    struct sim_property_data* property_data = NULL;

    DBG("[%s] %s: file_id: %04X",data->modemPath, __func__, fileid);

    sim_property_retry_data = g_try_new0(struct qti_retry_data, 1);

    sim_property_retry_data->retries = &(data->sim_get_properties_retries);
    sim_property_retry_data->maxRetries = MAX_GET_SIM_PROPERTIES_RETRIES;
    sim_property_retry_data->timeout = GET_SIM_PROPERTIES_RETRY_TIME_S;
    sim_property_retry_data->func = qti_read_sim_attributes;
    sim_property_retry_data->cb = qti_read_sim_attributes_cb;

    property_data = g_try_new0(struct sim_property_data, 1);
    property_data->sim = sim;
    property_data->sim_file_info.file_id = fileid;
    create_fileid_data(sim, fileid, property_data->sim_file_info.path, &(property_data->sim_file_info.path_len));

    DBG("[%s] %s: file_id: %04X",data->modemPath, __func__, fileid);

    sim_property_retry_data->data = property_data;

    sim_property_retry_data->user_cb = cb;
    sim_property_retry_data->user_data = user_data;
    snprintf(sim_property_retry_data->name, sizeof(sim_property_retry_data->name),
            "[%s] trying to get sim fileid: %04x", data->modemPath, fileid);

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                        data->retry_data_list, sim_property_retry_data);
    qti_retry_method_invoke(sim_property_retry_data);

}


static gboolean qti_read_transparent_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct sim_property_data* property_data = (struct sim_property_data*)retry_data->data;
    struct ofono_sim *sim = property_data->sim;
    struct sim_data *sd = ofono_sim_get_data(sim);
    ofono_sim_read_cb_t cb = retry_data->user_cb;
    unsigned char content_valid;
    unsigned int  content_len;
    unsigned char *content_data;
    bool isvalid;

    content_valid = property_data->sim_transparent_content.content_valid;
    if (content_valid)
        content_len = property_data->sim_transparent_content.content_len;

    isvalid = (content_len <= MMCLIENT_SIM_TRANSPARENT_MAX_LEN) && (content_len >=0);
    DBG("[%s] %s: File_id:%04x content_valid:%d content_len: %d", sd->modemPath, __func__,
                                                property_data->sim_file_info.file_id, content_valid, content_len);

    if (!content_valid ||!isvalid || (result != QTI_SUCCESS))  {
        ofono_error("[%s] %s: failed to read %s data", sd->modemPath, __func__, property_data->sim_file_info.file_id);
        CALLBACK_WITH_FAILURE(cb, NULL, 0, retry_data->user_data);
        goto finish;
    }

    content_data = g_try_malloc(content_len+1);
    memcpy(content_data, property_data->sim_transparent_content.content, content_len);
    content_data[content_len]='\0';
    DBG("[%s] [%s] file_id:%04x content: %s ", sd->modemPath, __func__, property_data->sim_file_info.file_id, content_data);

    CALLBACK_WITH_SUCCESS(cb, property_data->sim_transparent_content.content,
                                   property_data->sim_transparent_content.content_len, retry_data->user_data);

finish:
    g_free(content_data);
    content_data = NULL;
    g_free(property_data);
    retry_data->retry_src_id = 0;
    sd->retry_data_list = qti_retry_data_list_remove(sd->modemPath, sd->retry_data_list, retry_data);

}
static gboolean qti_read_transparent(gpointer user_data)
{
    struct sim_property_data *prop_data = (struct sim_property_data *)user_data;
    struct ofono_sim *sim = prop_data->sim;
    struct sim_data *sim_data = ofono_sim_get_data(sim);
    mmclient_status_t status;

    DBG("[%s] %s:start: %d  length:%d", sim_data->modemPath, __func__, prop_data->sim_file_start,prop_data->sim_file_length);
    if (prop_data->sim_file_info.file_id == SIM_EFSPN_FILEID) {

        prop_data->sim_transparent_content.content_valid = 1;
        prop_data->sim_transparent_content.content_len = strlen(sim_data->sim_info.spn);
        snprintf(prop_data->sim_transparent_content.content,
        		sizeof(prop_data->sim_transparent_content.content),
				"%s", sim_data->sim_info.spn);
        DBG("[%s] %s: SPN value %s", sim_data->modemPath, __func__, prop_data->sim_transparent_content.content);
    }
    else {
		status = mmclient_sim_read_transparent(sim_data->sim_handle, &(prop_data->sim_file_info),prop_data->sim_file_start,
											   prop_data->sim_file_length, &(prop_data->sim_transparent_content));
		if (status == MMCLIENT_FAILURE) {
			ofono_error("[%s] %s: failed to read %04x data", sim_data->modemPath, __func__, prop_data->sim_file_info.file_id);
			return FALSE;
		}
    }
    DBG("[%s] %s: FILE ID: %04x ", sim_data->modemPath, __func__, prop_data->sim_file_info.file_id);
    return TRUE;

}
static void qti_read_file_transparent(struct ofono_sim *sim, int fileid,
                int start, int length,
                const unsigned char *path,
                unsigned int path_len,
                ofono_sim_read_cb_t cb, void *user_data)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_property_retry_data;
    struct sim_property_data* property_data = NULL;

    sim_property_retry_data = g_try_new0(struct qti_retry_data, 1);

    sim_property_retry_data->retries = &(data->sim_get_properties_retries);
    sim_property_retry_data->maxRetries = MAX_GET_SIM_PROPERTIES_RETRIES;
    sim_property_retry_data->timeout = GET_SIM_PROPERTIES_RETRY_TIME_S;
    sim_property_retry_data->func = qti_read_transparent;
    sim_property_retry_data->cb = qti_read_transparent_cb;

    property_data = g_try_new0(struct sim_property_data, 1);
    property_data->sim = sim;
    property_data->sim_file_start = start;
    property_data->sim_file_length = length;
    property_data->sim_file_info.file_id = fileid;
    create_fileid_data(sim, fileid, property_data->sim_file_info.path, &(property_data->sim_file_info.path_len));

    sim_property_retry_data->data = property_data;
    sim_property_retry_data->user_cb = cb;
    sim_property_retry_data->user_data = user_data;
    snprintf(sim_property_retry_data->name, sizeof(sim_property_retry_data->name),
            "[%s] trying to get sim fileid: %04x", data->modemPath, fileid);

    DBG("[%s] %s: FILE ID: %04x length: %d  path_len:%d ", data->modemPath, __func__, fileid, length, path_len);
    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                                data->retry_data_list, sim_property_retry_data);
    qti_retry_method_invoke(sim_property_retry_data);

}

static gboolean qti_read_record_cb(int result, gpointer user_data)
{
    struct qti_retry_data* retry_data = user_data;
    struct sim_property_data* property_data = (struct sim_property_data*)retry_data->data;
    struct ofono_sim *sim = property_data->sim;
    struct sim_data *sd = ofono_sim_get_data(sim);
    ofono_sim_read_cb_t cb = retry_data->user_cb;
    unsigned char content_valid;
    unsigned char *content_data;
    unsigned int  content_len;
    bool isvalid;
    int i;

    content_valid = property_data->sim_record_content.content_valid;
    if (content_valid)
        content_len = property_data->sim_record_content.content_len;

    isvalid = (content_len <= MMCLIENT_SIM_RECORD_MAX_LEN) && (content_len >=0);

    if (!content_valid ||!isvalid || (result != QTI_SUCCESS))  {
        ofono_error("[%s] %s: failed to read %04x data", sd->modemPath, __func__, property_data->sim_file_info.file_id);
        CALLBACK_WITH_FAILURE(cb, NULL, 0, retry_data->user_data);
        goto finish;
    }

    content_data = g_try_malloc(content_len+1);
    memcpy(content_data, property_data->sim_record_content.content, content_len);
    content_data[content_len]='\0';
    DBG("[%s] [%s] FILE ID:%04x content:%s content_valid:%d content_len:%d ", sd->modemPath, __func__, property_data->sim_file_info.file_id,
                                                                              content_data, content_valid, content_len);

    CALLBACK_WITH_SUCCESS(cb, property_data->sim_record_content.content,
                              property_data->sim_record_content.content_len, retry_data->user_data);

finish:
    g_free(content_data);
    content_data = NULL;
    g_free(property_data);
    retry_data->retry_src_id = 0;
    sd->retry_data_list = qti_retry_data_list_remove(sd->modemPath, sd->retry_data_list, retry_data);
}

static gboolean qti_read_record(gpointer user_data)
{
    struct sim_property_data *prop_data = (struct sim_property_data *)user_data;
    struct ofono_sim *sim = prop_data->sim;
    struct sim_data *sim_data = ofono_sim_get_data(sim);
    mmclient_status_t status;
    status = mmclient_sim_read_record(sim_data->sim_handle, &(prop_data->sim_file_info), 1, 0, &(prop_data->sim_record_content));

    if (status == MMCLIENT_FAILURE) {
        ofono_error("[%s] %s: failed to read %04x data", sim_data->modemPath, __func__, prop_data->sim_file_info.file_id);
        return FALSE;
    }

    DBG("[%s] %s:FILEID:%04x rec_count:%d", sim_data->modemPath, __func__, prop_data->sim_file_info.file_id,prop_data->sim_file_attributes.rec_count);
    return TRUE;

}

static void qti_read_file_record(struct ofono_sim *sim,
                int fileid, int record, int length,
                const unsigned char *path,
                unsigned int path_len,
                ofono_sim_read_cb_t cb, void *user_data)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    struct qti_retry_data* sim_property_retry_data;
    struct sim_property_data* property_data = NULL;

    sim_property_retry_data = g_try_new0(struct qti_retry_data, 1);

    sim_property_retry_data->retries = &(data->sim_get_properties_retries);
    sim_property_retry_data->maxRetries = MAX_GET_SIM_PROPERTIES_RETRIES;
    sim_property_retry_data->timeout = GET_SIM_PROPERTIES_RETRY_TIME_S;
    sim_property_retry_data->func = qti_read_record;
    sim_property_retry_data->cb = qti_read_record_cb;

    property_data = g_try_new0(struct sim_property_data, 1);
    property_data->sim = sim;
    property_data->sim_file_record= record;
    property_data->sim_file_length = length;
    property_data->sim_file_info.file_id = fileid;
    create_fileid_data(sim, fileid, property_data->sim_file_info.path, &(property_data->sim_file_info.path_len));
    sim_property_retry_data->data = property_data;
    sim_property_retry_data->user_cb = cb;
    sim_property_retry_data->user_data = user_data;
    snprintf(sim_property_retry_data->name, sizeof(sim_property_retry_data->name),
            "[%s] trying to get sim fileid: %04x", data->modemPath, fileid);

    DBG("[%s] %s: FILE ID:%04x record :%d length:%d path :%s path_len:%d", data->modemPath,
                                                      __func__, fileid, record, length, path, path_len);
    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                        data->retry_data_list, sim_property_retry_data);
    qti_retry_method_invoke(sim_property_retry_data);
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
    retry_data->retry_src_id = 0;
    sd->retry_data_list = qti_retry_data_list_remove(sd->modemPath, sd->retry_data_list, retry_data);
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

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                    data->retry_data_list, sim_property_retry_data);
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
    retry_data->retry_src_id = 0;
    sd->retry_data_list = qti_retry_data_list_remove(sd->modemPath, sd->retry_data_list, retry_data);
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

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                        data->retry_data_list, sim_property_retry_data);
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
    sd = user_data;

    g_rec_mutex_lock(&lock);
    DBG("sim locked");

    sim = g_hash_table_lookup(hash_sim, sd);
    if (sim == NULL) {
        DBG("Can not find the sim: %p", sd);
        goto finish;
    }

    DBG("[%s] SIM state (%u)", sd->modemPath, sim_avail);
    if (qti_check_card_present(sd, sim_avail)) {
        qti_sim_inserted_notify(sim);
    }

finish:
    g_rec_mutex_unlock(&lock);
    DBG("sim unlocked");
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

    retry_data->retry_src_id = 0;
    data->retry_data_list = qti_retry_data_list_remove(data->modemPath, data->retry_data_list, retry_data);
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

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
            data->retry_data_list, sim_update_retry_data);
    qti_retry_method_invoke(sim_update_retry_data);

    data->sim_properties_update_src_id = 0;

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

    sd = user_data;

    g_rec_mutex_lock(&lock);
    DBG("sim locked");

    sim = g_hash_table_lookup(hash_sim, sd);
    if (sim == NULL) {
        DBG("Can not find the sim: %p", sd);
        goto finish;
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
        sd->sim_properties_update_src_id = g_idle_add(qti_get_sim_properties_updates, sim);
        DBG("[%s] qti_mmclient_sim_ind_cb_fn_t: sim_properties_update_src_id: %d", sd->modemPath,
                            sd->sim_properties_update_src_id);
    }


finish:
    g_rec_mutex_unlock(&lock);
    DBG("sim unlocked");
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

    retry_data->retry_src_id = 0;
    data->retry_data_list = qti_retry_data_list_remove(data->modemPath, data->retry_data_list, retry_data);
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

        data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                            data->retry_data_list, sim_status_retry_data);
        qti_retry_method_invoke(sim_status_retry_data);
    }
    else {

    }

    retry_data->retry_src_id = 0;
    data->retry_data_list = qti_retry_data_list_remove(data->modemPath, data->retry_data_list, retry_data);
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

    status = mmclient_sim_register_ind(data->sim_handle, qti_mmclient_sim_ind_cb_fn_t, sim_valid_mask, data);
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

        data->retry_data_list = qti_retry_data_list_append(data->modemPath,
                            data->retry_data_list, sim_ind_reg_retry_data);
        qti_retry_method_invoke(sim_ind_reg_retry_data);
    }
    else {

    }
    retry_data->retry_src_id = 0;
    data->retry_data_list = qti_retry_data_list_remove(data->modemPath, data->retry_data_list, retry_data);
}


static gboolean qti_get_sim_handler(gpointer user_data)
{
    struct ofono_sim *sim = (struct ofono_sim *)user_data;
    struct sim_data *data = ofono_sim_get_data(sim);
    mmclient_status_t status;

    data->sim_handle = mmclient_sim_get_srvc_hndl(data->nad_handle, qti_mmclient_sim_cb_func_t, data, &status);

    if(data->sim_handle != NULL && status == MMCLIENT_SUCCESS) {
        DBG("[%s] qti_sim_probe: data_handl=%s sim_handle=%s", data->modemPath, data->nad_handle, data->sim_handle);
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

    data->retry_data_list = qti_retry_data_list_append(data->modemPath,
            data->retry_data_list, sim_retry_data);
    qti_retry_method_invoke(sim_retry_data);

    data->sim_handle_src_id = 0;
    return FALSE;
}


static gboolean qti_sim_register(gpointer user)
{
    struct ofono_sim *sim = user;
    struct sim_data *data = ofono_sim_get_data(sim);
    DBG("[%s]", data->modemPath);
    ofono_sim_register(sim);

    data->sim_handle_src_id = g_idle_add(qti_create_sim_handler, sim);
    DBG("[%s] sim_handle_src_id: %d", data->modemPath, data->sim_handle_src_id);

    data->sim_register_src_id = 0;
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
    data->sim_properties_update_src_id = 0;
    data->retry_data_list = NULL;

    DBG("[%s] qti_sim_probe:  nad_handle=%s", data->modemPath, data->nad_handle);

    g_rec_mutex_lock(&lock);
    DBG("sim locked");
    g_hash_table_insert(hash_sim, data, sim);
    DBG("Added sim %p", data);
    g_rec_mutex_unlock(&lock);
    DBG("sim unlocked");

    data->sim_info.passwd_state = OFONO_SIM_PASSWORD_INVALID;
    for (i = 0; i < OFONO_SIM_PASSWORD_INVALID; i++)
        data->sim_info.retries[i] = -1;

    ofono_sim_set_data(sim, data);
    data->sim_register_src_id = g_idle_add(qti_sim_register, sim);
    DBG("[%s] qti_sim_probe sim_register_src_id: %d",
            data->modemPath, data->sim_register_src_id);
    return 0;
}

static void qti_sim_remove(struct ofono_sim *sim)
{
    struct sim_data *data = ofono_sim_get_data(sim);
    mmclient_status_t status;

    DBG("[%s] qti_sim_remove", data->modemPath);

    g_rec_mutex_lock(&lock);
    DBG("sim locked");
    g_hash_table_remove(hash_sim, data);
    DBG("removed sim: %p", data);

    ofono_sim_set_data(sim, NULL);

    DBG("[%s] qti_sim_remove: release SIM handle %p", data->modemPath,
            data->sim_handle);
    status = mmclient_sim_release_srvc_hndl(data->sim_handle);

    if (status == MMCLIENT_FAILURE)
        ofono_error("[%s] qti_sim_remove: failed to release  SIM handle", data->modemPath);

    DBG("[%s] qti_sim_remove: sim_properties_update_src_id %d", data->modemPath,
            data->sim_properties_update_src_id);
    if (data->sim_properties_update_src_id > 0) {
        g_source_remove(data->sim_properties_update_src_id);
    }

    DBG("[%s] qti_sim_remove: sim_register_src_id %d", data->modemPath,
            data->sim_register_src_id);
    if (data->sim_register_src_id > 0) {
        g_source_remove(data->sim_register_src_id);
    }

    DBG("[%s] qti_sim_remove: sim_handle_src_id %d", data->modemPath,
            data->sim_handle_src_id);
    if (data->sim_handle_src_id > 0) {
        g_source_remove(data->sim_handle_src_id);
    }

    while (data->retry_data_list != NULL) {
        struct qti_retry_data* retry_data = (struct qti_retry_data*)data->retry_data_list->data;
        data->retry_data_list = qti_retry_data_list_remove(data->modemPath, data->retry_data_list,  retry_data);
    }

    g_free(data);
    g_rec_mutex_unlock(&lock);
    DBG("sim unlocked");
}

static struct ofono_sim_driver driver = {
    .name                   = QTIMODEM,
    .probe                  = qti_sim_probe,
    .remove                 = qti_sim_remove,
    .read_imsi              = qti_read_imsi,
    .read_file_info         = qti_read_file_info,
    .read_file_transparent  = qti_read_file_transparent,
    .read_file_linear       = qti_read_file_record,
    .read_file_cyclic       = qti_read_file_record,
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
    hash_sim = g_hash_table_new(g_direct_hash, g_direct_equal);
}

void qti_sim_exit(void)
{
    g_hash_table_destroy(hash_sim);
    ofono_sim_driver_unregister(&driver);
}
