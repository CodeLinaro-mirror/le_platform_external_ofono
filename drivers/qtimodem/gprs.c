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
#include <ofono/gprs.h>
#include <plugins/qti.h>

#include "ofono.h"
#include "common.h"
#include "qtimodem.h"

struct gprs_data {
    mmclient_nad_hndl_t nad_handle;
    int ofono_attached;
    const char *modemPath;
};


static void qti_set_attached(struct ofono_gprs *gprs, int attached,
                    ofono_gprs_cb_t cb, void *user_data)
{
    struct gprs_data *data = ofono_gprs_get_data(gprs);

    DBG("[%s] %s attached %d", data->modemPath, __func__, attached);

    data->ofono_attached = attached;
    CALLBACK_WITH_SUCCESS(cb, user_data);
}


static void qti_attached_status(struct ofono_gprs *gprs,
                ofono_gprs_status_cb_t cb, void *user_data)
{
    struct gprs_data *data = ofono_gprs_get_data(gprs);
    DBG("[%s] %s ofono status: %d", data->modemPath, __func__, data->ofono_attached);
    CALLBACK_WITH_SUCCESS(cb, data->ofono_attached, user_data);
}


static void query_max_cids(struct ofono_gprs *gprs)
{
    struct gprs_data *data = ofono_gprs_get_data(gprs);
    DBG("[%s] %s", data->modemPath, __func__);
    ofono_gprs_set_cid_range(gprs, 1, 100);
}

static gboolean qti_gprs_register(gpointer user_data)
{
    struct ofono_gprs *gprs = user_data;
    struct gprs_data *data = ofono_gprs_get_data(gprs);

    DBG("[%s] %s", data->modemPath, __func__);
    ofono_gprs_register(gprs);

    ofono_gprs_status_notify(gprs, NETWORK_REGISTRATION_STATUS_REGISTERED);

    return FALSE;
}


static int qti_gprs_probe(struct ofono_gprs *gprs,
                unsigned int vendor, void *user_data)
{
    struct gprs_data *data;
    struct qti_data *qti_data = user_data;

    data = g_new0(struct gprs_data, 1);
    data->modemPath = ofono_modem_get_path(qti_data->modem);
    data->nad_handle = qti_data->nad_handle;

    DBG("[%s] %s", data->modemPath, __func__);

    ofono_gprs_set_data(gprs, data);
    query_max_cids(gprs);
    g_idle_add(qti_gprs_register, gprs);

    return 0;
}

static void qti_gprs_remove(struct ofono_gprs *gprs)
{
    struct gprs_data *data = ofono_gprs_get_data(gprs);
    DBG("[%s] %s", data->modemPath, __func__);
    ofono_gprs_set_data(gprs, NULL);
    g_free(data);
}

static struct ofono_gprs_driver driver = {
    .name               = QTIMODEM,
    .probe              = qti_gprs_probe,
    .remove             = qti_gprs_remove,
    .set_attached       = qti_set_attached,
    .attached_status    = qti_attached_status,
};

void qti_gprs_init(void)
{
    ofono_gprs_driver_register(&driver);
}

void qti_gprs_exit(void)
{
    ofono_gprs_driver_unregister(&driver);
}
