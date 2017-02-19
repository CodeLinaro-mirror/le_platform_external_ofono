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
#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <error.h>
#include <ofono/log.h>
#include <ofono/modem.h>
#include <ofono/gprs-context.h>
#include <plugins/qti.h>
#include "qtimodem.h"


#define MAX_DATA_HANDLE_RETRIES 20
#define DATA_HANDLE_RETRY_TIME_S 5

#define MAX_START_DATA_CALL_RETRIES 3
#define START_DATA_CALL_RETRY_TIME_S 5


struct gprs_context_data {
    mmclient_nad_hndl_t nad_handle;
    mmclient_data_hndl_t data_handle;
    unsigned int active_context;
    mmclient_call_params_t call_params;
    ofono_gprs_context_cb_t gprs_cb;
    void *cb_data;
    const char *modemPath;
};


int gprs_context_set_ipv4_settings(struct ofono_gprs_context *gc, mmclient_addr_info_t* mmclient_addr)
{
    struct gprs_context_data *data = ofono_gprs_context_get_data(gc);
    char ip[INET_ADDRSTRLEN];
    char mask[INET_ADDRSTRLEN];
    const char *dns[3];
    char *ipAddr = NULL;
    char gateway[INET_ADDRSTRLEN];
    uint32_t localIpAddr;

    localIpAddr = ntohl(mmclient_addr->iface_addr.addr.ipv4);
    inet_ntop(AF_INET, &(localIpAddr), ip, INET_ADDRSTRLEN);

    DBG("[%s] [mmclient_addr->iface_mask=%ul]", data->modemPath, mmclient_addr->iface_mask);
    localIpAddr = mmclient_addr->iface_mask;
    localIpAddr = 0xFFFFFFFF ^ (1 << 32 - localIpAddr) - 1;
    snprintf(mask, sizeof(mask), "%d.%d.%d.%d", (localIpAddr & 0xFF000000) >> 24,(localIpAddr & 0x00FF0000) >> 16, (localIpAddr & 0x0000FF00) >> 8, localIpAddr & 0xFF);

    ipAddr = alloca(INET_ADDRSTRLEN);

    localIpAddr = ntohl(mmclient_addr->dnsp_addr.addr.ipv4);
    inet_ntop(AF_INET, &(localIpAddr), ipAddr, INET_ADDRSTRLEN);
    dns[0] = ipAddr;

    ipAddr = alloca(INET_ADDRSTRLEN);
    localIpAddr = ntohl(mmclient_addr->dnss_addr.addr.ipv4);
    inet_ntop(AF_INET, &(localIpAddr), ipAddr, INET_ADDRSTRLEN);
    dns[1] = ipAddr;

    dns[2] = NULL;

    localIpAddr = ntohl(mmclient_addr->gtwy_addr.addr.ipv4);
    inet_ntop(AF_INET, &(localIpAddr), gateway, INET_ADDRSTRLEN);

    DBG("[%s] [address=%s,mask=%s,dns1=%s,dns2=%s,gateways=%s]",
               data->modemPath, ip, mask, dns[0], dns[1], gateway);

    ofono_gprs_context_set_ipv4_gateway(gc, (const char *)gateway);
    ofono_gprs_context_set_ipv4_netmask(gc, (const char *)mask);
    ofono_gprs_context_set_ipv4_address(gc, (const char *)ip, TRUE);
    ofono_gprs_context_set_ipv4_dns_servers(gc, dns);

    return 0;
}


int gprs_context_set_ipv6_settings(struct ofono_gprs_context *gc, mmclient_addr_info_t* mmclient_addr)
{
    struct gprs_context_data *data = ofono_gprs_context_get_data(gc);
    char ip[INET6_ADDRSTRLEN];
    const char *dns[3];
    char *ipAddr = NULL;
    char gateway[INET6_ADDRSTRLEN];

    inet_ntop(AF_INET6, mmclient_addr->iface_addr.addr.ipv6, ip, INET6_ADDRSTRLEN);

    ipAddr = alloca(INET6_ADDRSTRLEN);
    inet_ntop(AF_INET6, mmclient_addr->dnsp_addr.addr.ipv6, ipAddr, INET6_ADDRSTRLEN);
    dns[0] = ipAddr;

    ipAddr = alloca(INET6_ADDRSTRLEN);
    inet_ntop(AF_INET6, mmclient_addr->dnss_addr.addr.ipv6, ipAddr, INET6_ADDRSTRLEN);
    dns[1] = ipAddr;

    dns[2] = NULL;

    inet_ntop(AF_INET6, mmclient_addr->gtwy_addr.addr.ipv6, gateway, INET6_ADDRSTRLEN);

    DBG("[%s] [address=%s,dns1=%s,dns2=%s,gateways=%s]", data->modemPath, ip, dns[0], dns[1], gateway);

    ofono_gprs_context_set_ipv6_gateway(gc, (const char *)gateway);
    ofono_gprs_context_set_ipv6_address(gc, (const char *)ip);
    ofono_gprs_context_set_ipv6_dns_servers(gc, (const char **)dns);

    return 0;
}

static void qti_activate_primary(struct ofono_gprs_context *gc,
                                const struct ofono_gprs_primary_context *ctx,
                                ofono_gprs_context_cb_t cb, void *user_data)
{
    struct gprs_context_data *data = ofono_gprs_context_get_data(gc);
    int retry;

    const char *interface;
    mmclient_status_t status;
    DBG("[%s] cid %u", data->modemPath, ctx->cid);

    data->active_context = ctx->cid;
    data->gprs_cb = cb;
    data->cb_data = user_data;
    switch (ctx->proto) {
    case OFONO_GPRS_PROTO_IP:
        data->call_params.ip_family = MMCLIENT_IP_FAMILY_V4;
        break;
    case OFONO_GPRS_PROTO_IPV6:
        data->call_params.ip_family = MMCLIENT_IP_FAMILY_V6;
        break;
    case OFONO_GPRS_PROTO_IPV4V6:
        data->call_params.ip_family = MMCLIENT_IP_FAMILY_V4V6;
        break;
    default:
        goto error;
    }

    switch(ctx->auth_method) {
    case OFONO_GPRS_AUTH_METHOD_CHAP:
        data->call_params.auth_pref = MMCLIENT_AUTH_PREF_CHAP;
        break;
    case OFONO_GPRS_AUTH_METHOD_PAP:
        data->call_params.auth_pref = MMCLIENT_AUTH_PREF_PAP;
        break;
    default:
        goto error;
    }

    data->call_params.tech_pref = MMCLIENT_TECH_PREF_NONE; // dynamic
    strncpy(data->call_params.apn_name, ctx->apn, strlen(ctx->apn));
    strncpy(data->call_params.user_name, ctx->username, strlen(ctx->username));
    strncpy(data->call_params.password, ctx->password, strlen(ctx->password));

    DBG("[%s] apn: %s, username: %s, password: %s", data->modemPath, ctx->apn, ctx->username, ctx->password);

    for (retry = 0; retry < MAX_START_DATA_CALL_RETRIES; retry ++)
    {
        status = MMCLIENT_FUNC_INVOKE(qti_mmclient_data_start_call,
                               MMCLIENT_DATA_START_CALL)(data->data_handle, &(data->call_params));

        if (status == MMCLIENT_SUCCESS) {
            DBG("[%s] start data call return OK ", data->modemPath);
            return;
        }

        DBG("[%s] start data call return failure [try %d]", data->modemPath, retry);
        g_usleep (START_DATA_CALL_RETRY_TIME_S * G_USEC_PER_SEC);
    }

    DBG("[%s] start data call return failure ", data->modemPath);
error:
    data->active_context = 0;
    CALLBACK_WITH_FAILURE(cb, user_data);
}

static void qti_deactivate_primary(struct ofono_gprs_context *gc,
                                unsigned int cid,
                                ofono_gprs_context_cb_t cb, void *user_data)
{
    struct gprs_context_data *data = ofono_gprs_context_get_data(gc);
    mmclient_status_t status;
    DBG("[%s] cid %u", data->modemPath, cid);
    DBG("[%s] %s", data->modemPath, __func__);
    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_data_stop_call,
                                  MMCLIENT_DATA_STOP_CALL)(data->data_handle);
    if (status == MMCLIENT_SUCCESS) {
        DBG("[%s] calling stop call OK ", data->modemPath);
        data->active_context = 0;
        CALLBACK_WITH_SUCCESS(cb, user_data);
    } else {
        DBG("[%s] calling stop call failure", data->modemPath);
        CALLBACK_WITH_FAILURE(cb, user_data);
    }
}

void qti_mmclient_data_cb_func_t(mmclient_data_hndl_t *data_hndl , void *user_data,
                                                                    mmclient_data_call_evt_t evt)
{
    mmclient_status_t status;
    mmclient_call_info_t call_info;
    int retVal;
    mmclient_call_end_reason_t ce;

    struct ofono_gprs_context *gc;
    struct gprs_context_data *data;
    struct ofono_modem *modem;

    uint32_t num_addrs;
    char iface[MMCLIENT_MAX_IFACE_NAME_LEN + 1];

    if (data_hndl == NULL)
    {
        ofono_error("[%s] invalid mmclient_data_cb. data_hndl is NULL ",  __func__);
        return;
    }

    if (user_data == NULL)
    {
        ofono_error("[%s] invalid mmclient_data_cb. user_data is NULL ",  __func__);
        return;
    }

    gc = user_data;
    data = ofono_gprs_context_get_data(gc);
    modem= ofono_gprs_context_get_modem(gc);

    DBG("[%s] %s", data->modemPath, __func__);

    switch (evt) {
    case MMCLIENT_DATA_EVT_NET_NO_NET:  // Call disconnected
        ofono_error("[%s] Data Call Disconnected. data_handl %p ", data->modemPath, data_hndl);
        status = MMCLIENT_FUNC_INVOKE(qti_mmclient_data_get_call_end_reason, MMCLIENT_DATA_GET_CALL_END_REASON)(data_hndl, &ce);
        if (status == MMCLIENT_SUCCESS) {
            DBG("[%s] %s mmclient_data_get_call_end_reason success. ip family: %d", data->modemPath, __func__, ce.ip_family);
            if (ce.ip_family == MMCLIENT_IP_FAMILY_V4) {
                mmclient_ce_info_t ip4 = ce.ip4;
                ofono_error("[%s] %s Call disconnected. type: %d code: %d", data->modemPath, __func__, ip4.type, ip4.code);
            } else if (ce.ip_family == MMCLIENT_IP_FAMILY_V6) { // not supported in this release
            } else if (ce.ip_family == MMCLIENT_IP_FAMILY_V4V6) { // not supported in this release
            }
        } else {
                ofono_error("[%s] %s mmclient_data_get_call_end_reason fails", data->modemPath, __func__);
        }
        break;

    case MMCLIENT_DATA_EVT_NET_DELADDR:       //Address was removed from the interface
    case MMCLIENT_DATA_EVT_NET_NEWADDR:       // A new address was added on an existing call
    case MMCLIENT_DATA_EVT_NET_RECONFIGURED:  // Existing call address was reconfigured
    case MMCLIENT_DATA_EVT_NET_IS_CONN:       // call connected
        DBG("[%s] Call connected", data->modemPath);

        // Get the call info
        status = MMCLIENT_FUNC_INVOKE(qti_mmclient_data_get_call_info,
                                      MMCLIENT_DATA_GET_CALL_INFO)(data_hndl, &call_info);
        if (status == MMCLIENT_FAILURE) {
            ofono_error("[%s] %s: Can not get call info from modem manager!", data->modemPath, __func__);
            CALLBACK_WITH_FAILURE(data->gprs_cb, data->cb_data);
            return;
        }

        num_addrs = call_info.num_addrs;
        DBG("[%s] num_addrs=%d", data->modemPath, num_addrs);
        if (num_addrs < 1) {
            ofono_error("The IP address number is NULL");
            CALLBACK_WITH_FAILURE(data->gprs_cb, data->cb_data);
            return;
        }

        strncpy (iface, call_info.iface, sizeof(iface));
        DBG("[%s] interface=%s", data->modemPath, iface);
        if (strlen(iface) == 0) {
            ofono_error(" Call information is NULL");
            CALLBACK_WITH_FAILURE(data->gprs_cb, data->cb_data);
            return;
        }

        ofono_gprs_context_set_interface(gc, iface);

        if (call_info.addrs[0].iface_addr.ip_type == AF_INET)
            retVal = gprs_context_set_ipv4_settings(gc, &(call_info.addrs[0]));
        else
            retVal = gprs_context_set_ipv6_settings(gc, &(call_info.addrs[0]));

        if (retVal != 0)
            ofono_error("can not set up IP information");
        else
            CALLBACK_WITH_SUCCESS(data->gprs_cb, data->cb_data);

        break;
    }
    return;
}


static int qti_gprs_context_probe(struct ofono_gprs_context *gc,
                                        unsigned int vendor, void *data)
{
    struct gprs_context_data *gcd = g_new0(struct gprs_context_data, 1);
    struct qti_data *qti_data = data;
    int data_handle_retries;

    if (gcd == NULL) {
        DBG(" gcd NULL Pointer : %s",  __func__);
        return -1;
    }

    gcd->modemPath = ofono_modem_get_path(qti_data->modem);
    gcd->nad_handle = qti_data->nad_handle;

    DBG("[%s] %s", gcd->modemPath, __func__);
    ofono_gprs_context_set_data(gc, gcd);

    if (gcd->nad_handle != 0)
        DBG("[%s] %s gcd->nad_handle: %s", gcd->modemPath, __func__, gcd->nad_handle);
    else
        DBG("[%s] %s gcd->nad_handle is NULL", gcd->modemPath, __func__);


    for (data_handle_retries = 0; data_handle_retries < MAX_DATA_HANDLE_RETRIES; data_handle_retries ++) {
        DBG("[%s] %s try to get data_handle: %d", gcd->modemPath, __func__, data_handle_retries);
        gcd->data_handle = MMCLIENT_FUNC_INVOKE(qti_mmclient_data_get_srvc_hndl,
                          MMCLIENT_DATA_GET_SRVC_HNDL)(gcd->nad_handle, qti_mmclient_data_cb_func_t, gc);
        if (gcd->data_handle != NULL) {
            DBG("[%s] %s data_handle: %p", gcd->modemPath, __func__, gcd->data_handle);
            return 0;
        }

        g_usleep (DATA_HANDLE_RETRY_TIME_S * G_USEC_PER_SEC);
    }

    ofono_error("[%s] %s: failed to get data handler", gcd->modemPath, __func__);
    return -1;
}

static void qti_gprs_context_remove(struct ofono_gprs_context *gc)
{
    struct gprs_context_data *data = ofono_gprs_context_get_data(gc);
    struct ofono_modem *modem;
    mmclient_status_t status;

    // release the data handler
    status = MMCLIENT_FUNC_INVOKE(qti_mmclient_data_release_srvc_hndl,
                                   MMCLIENT_DATA_RELEASE_SRVC_HNDL)(data->nad_handle);
    DBG("mmclient_data_release_srvc_hndl: status: %d", status);

    if (status != MMCLIENT_SUCCESS) {
        modem = ofono_gprs_context_get_modem(gc);
        ofono_error("Can not release data service handle(%p)", data->nad_handle);
    }

    ofono_gprs_context_set_data(gc, NULL);
    g_free(data);
}

static struct ofono_gprs_context_driver driver =
{
    .name               = QTIMODEM,
    .probe              = qti_gprs_context_probe,
    .remove             = qti_gprs_context_remove,
    .activate_primary   = qti_activate_primary,
    .deactivate_primary = qti_deactivate_primary,
};

void qti_gprs_context_init(void)
{
    ofono_gprs_context_driver_register(&driver);
}

void qti_gprs_context_exit(void)
{
    ofono_gprs_context_driver_unregister(&driver);
}
