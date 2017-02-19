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

#include <ofono/log.h>
#include <ofono/modem.h>
#include <ofono/radio-settings.h>
#include <plugins/qti.h>
#include "qtimodem.h"
#define QTI_BAND_ANY 0x3FFFFFFF

struct radio_settings_data {
    mmclient_nad_hndl_t nad_handle;
    mmclient_nw_reg_hndl_t reg_handle;
    mmclient_nw_reg_radio_settings_t  radio_settings;
    const char *modemPath;
};

static const struct qti_band_gsm_table {
    enum ofono_radio_band_gsm band_gsm;
    unsigned int band_qti;
} qti_band_gsm_table[] = {
    { OFONO_RADIO_BAND_GSM_ANY, 0x1 },
    { OFONO_RADIO_BAND_GSM_850, 0x2 },
    { OFONO_RADIO_BAND_GSM_900P, 0x4 },
    { OFONO_RADIO_BAND_GSM_900E, 0x8 },
    { OFONO_RADIO_BAND_GSM_1800, 0x10},
    { OFONO_RADIO_BAND_GSM_1900, 0x20},
};

static const struct qti_band_umts_table {
    enum ofono_radio_band_umts band_umts;
    unsigned int band_qti;
} qti_band_umts_table[] = {
    { OFONO_RADIO_BAND_UMTS_ANY, 0x1 },
    { OFONO_RADIO_BAND_UMTS_850, 0x2 },
    { OFONO_RADIO_BAND_UMTS_900, 0x4},
    { OFONO_RADIO_BAND_UMTS_1700AWS,  0x8},
    { OFONO_RADIO_BAND_UMTS_1900, 0x10 },
    { OFONO_RADIO_BAND_UMTS_2100, 0x20},
};

#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))

static unsigned int band_gsm_to_qti(enum ofono_radio_band_gsm band)
{
    size_t i;

    for (i = 0; i < ARRAY_SIZE(qti_band_gsm_table); i++) {
        if (qti_band_gsm_table[i].band_gsm == band) {
            return qti_band_gsm_table[i].band_qti;
        }
    }

    return 0;
}

static unsigned int band_umts_to_qti(enum ofono_radio_band_umts band)
{
    size_t i;

    for (i = 0; i < ARRAY_SIZE(qti_band_umts_table); i++) {
        if (qti_band_umts_table[i].band_umts == band) {
            return qti_band_umts_table[i].band_qti;
        }
    }
    return 0;
}

static enum ofono_radio_band_gsm band_gsm_from_qti(unsigned int band)
{
    size_t i;

    if (band == QTI_BAND_ANY)
        return OFONO_RADIO_BAND_UMTS_ANY;

    for (i = ARRAY_SIZE(qti_band_gsm_table) - 1; i > 0; i--) {
        if (qti_band_gsm_table[i].band_qti & band)
            return qti_band_gsm_table[i].band_gsm;
    }
    return OFONO_RADIO_BAND_GSM_ANY;
}

static enum ofono_radio_band_umts band_umts_from_qti(unsigned int band)
{
    int i;

    if (band == QTI_BAND_ANY)
        return OFONO_RADIO_BAND_UMTS_ANY;

    for (i = ARRAY_SIZE(qti_band_umts_table) - 1; i > 0; i--) {
        if (qti_band_umts_table[i].band_qti & band)
            return qti_band_umts_table[i].band_umts;
    }
    return OFONO_RADIO_BAND_UMTS_ANY;
}

static void qti_query_rat_mode(struct ofono_radio_settings *rs,
            ofono_radio_settings_rat_mode_query_cb_t cb, void *data)
{
    struct radio_settings_data *rsd = ofono_radio_settings_get_data(rs);
    enum ofono_radio_access_mode mode;
    mmclient_status_t status;
    DBG("[%s] %s", rsd->modemPath, __func__);

    status =  MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_get_radio_settings,
            MMCLIENT_NW_REG_GET_RADIO_SETTINGS)(rsd->reg_handle, &(rsd->radio_settings));

    if (status == MMCLIENT_SUCCESS) {
        switch( rsd->radio_settings.tech_pref) {
        case MMCLIENT_NW_REG_TECH_PREF_ANY:
            mode = OFONO_RADIO_ACCESS_MODE_ANY;
            break;
        case MMCLIENT_NW_REG_TECH_PREF_GSM:
            mode = OFONO_RADIO_ACCESS_MODE_GSM;
            break;
        case MMCLIENT_NW_REG_TECH_PREF_UMTS:
            mode = OFONO_RADIO_ACCESS_MODE_UMTS;
            break;
        case MMCLIENT_NW_REG_TECH_PREF_LTE:
            mode = OFONO_RADIO_ACCESS_MODE_LTE;
            break;
        default:
            CALLBACK_WITH_FAILURE(cb, -1, data);
            return;
        }
        CALLBACK_WITH_SUCCESS(cb, mode, data);
    } else  {
        CALLBACK_WITH_FAILURE(cb, -1, data);
    }
}

static void qti_set_rat_mode(struct ofono_radio_settings *rs,
                enum ofono_radio_access_mode mode,
                ofono_radio_settings_rat_mode_set_cb_t cb,
                void *data)
{
    struct radio_settings_data *rsd = ofono_radio_settings_get_data(rs);
    mmclient_status_t status;

    DBG("[%s] %s", rsd->modemPath, __func__);
    switch (mode) {
    case OFONO_RADIO_ACCESS_MODE_ANY:
        rsd->radio_settings.tech_pref = MMCLIENT_NW_REG_TECH_PREF_ANY;
        break;

    case OFONO_RADIO_ACCESS_MODE_GSM:
        rsd->radio_settings.tech_pref = MMCLIENT_NW_REG_TECH_PREF_GSM;
        break;

    case OFONO_RADIO_ACCESS_MODE_UMTS:
        rsd->radio_settings.tech_pref = MMCLIENT_NW_REG_TECH_PREF_UMTS;
        break;

    case OFONO_RADIO_ACCESS_MODE_LTE:
        rsd->radio_settings.tech_pref = MMCLIENT_NW_REG_TECH_PREF_LTE;
        break;
    }
    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_set_radio_settings,
            MMCLIENT_NW_REG_SET_RADIO_SETTINGS)(rsd->reg_handle, &(rsd->radio_settings));
    if (status == MMCLIENT_SUCCESS)
        CALLBACK_WITH_SUCCESS(cb, data);
    else
        CALLBACK_WITH_FAILURE(cb, data);
}

static void qti_query_band(struct ofono_radio_settings *rs,
        ofono_radio_settings_band_query_cb_t cb, void *data)
{

    struct radio_settings_data *rsd = ofono_radio_settings_get_data(rs);

    enum ofono_radio_band_gsm band_gsm;
    enum ofono_radio_band_umts band_umts;
    mmclient_status_t status;

    DBG("[%s] %s", rsd->modemPath, __func__);
    status =  MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_get_radio_settings,
                       MMCLIENT_NW_REG_GET_RADIO_SETTINGS)(rsd->reg_handle, &(rsd->radio_settings));
    if (status == MMCLIENT_SUCCESS) {
        band_gsm = band_gsm_from_qti(rsd->radio_settings.gsm_band);
        band_umts = band_umts_from_qti(rsd->radio_settings.umts_band);
        CALLBACK_WITH_SUCCESS(cb, band_gsm, band_umts, data);
    } else {
        CALLBACK_WITH_FAILURE(cb, -1, -1, data);
    }
}

static void qti_set_band(struct ofono_radio_settings *rs,
                    enum ofono_radio_band_gsm band_gsm,
                    enum ofono_radio_band_umts band_umts,
                    ofono_radio_settings_band_set_cb_t cb,
                    void *data)
{
    struct radio_settings_data *rsd = ofono_radio_settings_get_data(rs);
    mmclient_status_t status;
    DBG("[%s] %s", rsd->modemPath, __func__);
    DBG(" band_gsm: %d, band_umts: %d", band_gsm, band_umts);
    rsd->radio_settings.gsm_band = band_gsm_to_qti(band_gsm);
    DBG(" rsd->radio_settings.gsm_band: %d", rsd->radio_settings.gsm_band);

    if (!(rsd->radio_settings.gsm_band))
        goto error;
    rsd->radio_settings.umts_band = band_umts_to_qti(band_umts);
    DBG(" rsd->radio_settings.umts_band: %d", rsd->radio_settings.umts_band);
    if (!(rsd->radio_settings.umts_band))
        goto error;

    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_set_radio_settings,
             MMCLIENT_NW_REG_SET_RADIO_SETTINGS)(rsd->reg_handle, &(rsd->radio_settings));
    DBG("mmclient_nw_reg_set_radio_settings. status: %d", status);
    if (status != MMCLIENT_SUCCESS)
        goto error;

    CALLBACK_WITH_SUCCESS(cb, data);
    return;

error:
    CALLBACK_WITH_FAILURE(cb, data);
}


static gboolean qti_radio_settings_register(gpointer user)
{
    struct ofono_radio_settings *rs = user;
    struct radio_settings_data *rsd = ofono_radio_settings_get_data(rs);

    DBG("[%s] %s", rsd->modemPath, __func__);
    ofono_radio_settings_register(rs);

    return FALSE;
}


static int qti_radio_settings_probe(struct ofono_radio_settings *rs,
                    unsigned int vendor, void *user_data)
{
    struct radio_settings_data *data = g_new0(struct radio_settings_data, 1);
    struct qti_data *qti_data = user_data;
    data->modemPath = ofono_modem_get_path(qti_data->modem);
    data->nad_handle = qti_data->nad_handle;

    DBG("[%s] %s", data->modemPath, __func__);
    ofono_radio_settings_set_data(rs, data);

    if (qti_data->reg_handle != NULL) {
        data->reg_handle= qti_data->reg_handle;
        DBG("[%s] %s reg_handle: %p", data->modemPath, __func__, data->reg_handle);
    } else {
        data->reg_handle = MMCLIENT_FUNC_INVOKE(qti_mmclient_nw_reg_get_srvc_hndl,
                             MMCLIENT_NW_REG_GET_SRVC_HNDL)(data->nad_handle, rs);
        if (data->reg_handle == NULL) {
            ofono_error("[%s] %s: failed to get reg handle", data->modemPath, __func__);
            return -1;
        }
        qti_data->reg_handle = data->reg_handle;
        DBG("[%s] %s reg_handle: %p", data->modemPath, __func__, data->reg_handle);
    }
    DBG("[%s] %s reg_handle: %p", data->modemPath, __func__, data->reg_handle);
    g_idle_add(qti_radio_settings_register, rs);
    DBG("[%s] %s", data->modemPath, __func__);

    return 0;
}

static void qti_radio_settings_remove(struct ofono_radio_settings *rs)
{
    struct radio_settings_data *data = ofono_radio_settings_get_data(rs);

    DBG("[%s] %s", data->modemPath, __func__);
    ofono_radio_settings_set_data(rs, NULL);

    g_free(data);
}

static struct ofono_radio_settings_driver driver = {
    .name           = QTIMODEM,
    .probe          = qti_radio_settings_probe,
    .remove         = qti_radio_settings_remove,
/* Not supported in this release
    .query_rat_mode  = qti_query_rat_mode,
    .set_rat_mode    = qti_set_rat_mode,
    .query_band      = qti_query_band,
    .set_band        = qti_set_band,
*/
};

void qti_radio_settings_init(void)
{
    ofono_radio_settings_driver_register(&driver);
}

void qti_radio_settings_exit(void)
{
    ofono_radio_settings_driver_unregister(&driver);
}
