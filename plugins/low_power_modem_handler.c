/*
 * Copyright (c) 2018, The Linux Foundation. All rights reserved.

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

#include <errno.h>
#include <ctype.h>
#include <stdlib.h>

#include <libudev.h>
#include <sys/types.h>
#include <sys/socket.h>

#include <gdbus.h>
#include <glib.h>
#include <string.h>

#define OFONO_API_SUBJECT_TO_CHANGE
#include <ofono/plugin.h>
#include <ofono/modem.h>
#include <ofono/dbus.h>
#include <ofono/log.h>

#include "low_power_modem_handler.h"

static GSList* g_registered_sleep = NULL;
static GSList* g_registered_resume = NULL;
static int g_fd = -1;
static int g_lockfd = -1;

static DBusConnection *connection = NULL;

static gboolean get_token(char *pstr, int len, char **pstart)
{
	gboolean ret = FALSE;
	while (len > 0 && (' ' == *pstr || '\t' == *pstr ||
			   '\n' == *pstr || '\0' == *pstr)) {
		++pstr;
		--len;
	}

	if (len > 0) {
		*pstart = pstr;
		ret = TRUE;
	}

	return ret;
}

void subscribe_lpm_related_event(enter_lpm_cb_t func, gboolean sleep)
{
	if (sleep)
		g_registered_sleep = g_slist_prepend(g_registered_sleep, func);
	else
		g_registered_resume = g_slist_prepend(g_registered_resume, func);
}

static struct udev *udev_ctx;
static struct udev_monitor *udev_mon;
static guint udev_watch = 0;

static int get_suspend_lock()
{
	DBusMessage *msg;
	DBusMessageIter iter;
        DBusPendingCall *call;
	DBusMessage *reply;
	DBusError* err;

	DBG("try to get get suspend Lock");

        msg = dbus_message_new_method_call("org.freedesktop.login1",
                                           "/org/freedesktop/login1",
                                           "org.freedesktop.login1.Manager",
                                           "Inhibit");
        if (msg == NULL) {
                ofono_error("%s: dbus_message_new_method Inhibit call failed", __func__);
                return -1;
        }

	const char* what = "sleep";
	const char* who = "ofono";
	const char* why = "modem event error";
	const char* mode = "delay";

	dbus_message_iter_init_append(msg, &iter);
	dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &what);
	dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &who);
	dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &why);
	dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &mode);

	reply = dbus_connection_send_with_reply_and_block(connection, msg, 1000, err);
	if (NULL == reply) {
                ofono_error("%s: Inhibit call get reply failed", __func__);
		dbus_message_unref(msg);
		return -1;
	}

	if (dbus_message_get_type(reply) == DBUS_MESSAGE_TYPE_ERROR) {
		ofono_error("%s: ERROR reply to get inhibitor lock", __func__);
		return FALSE;
	}

	if (dbus_message_iter_init(reply, &iter) == FALSE) {
		ofono_error("%s: error initializing iter", __func__);
		return FALSE;
	}

	if (dbus_message_iter_get_arg_type(&iter) != DBUS_TYPE_UNIX_FD) {
		ofono_error("%s: type != DBUS_TYPE_UNIX_FD!", __func__);
		return FALSE;
	}

        dbus_message_iter_get_basic(&iter, &g_lockfd);

	dbus_message_unref(reply);
	DBG("get lock OK %d", g_lockfd);

	return 0;
}

static gboolean misc_event(GIOChannel *channel, GIOCondition cond,
			   gpointer user_data)
{
	char udev_msg[512] = {0};
	char* pmsg = udev_msg;
	ssize_t len = -1;
	int token_len = 0;
	GSList *cb;

	DBG("wakeup uevent received");

	if (cond & (G_IO_ERR | G_IO_HUP | G_IO_NVAL)) {
		ofono_warn("Error with udev monitor channel");
		udev_watch = 0;
		return FALSE;
	}

	len = recv(g_fd, udev_msg, 512, MSG_DONTWAIT);

	if (len < 0) {
		udev_watch = 0;
		return FALSE;
	}

	while (get_token(pmsg, len, &pmsg)) {
		size_t slen = strlen(pmsg);
		len -= slen;

		DBG("LPM fd READ:%p - %s : %d -> %d", pmsg, pmsg, (int)slen, (int)len);

		if (0 == memcmp(pmsg, "STATE=suspend start", 19)) {

			DBG("system enter low power mode");

			for (cb = g_registered_sleep; cb; cb = cb->next) {
					 enter_lpm_cb_t func = cb->data;
					 func();
			}

			// release the inhibitor lock
			if (-1 != g_lockfd) {
				close(g_lockfd);
				g_lockfd = -1;
			}

			break;

		} else if (0 == memcmp(pmsg, "STATE=resume complete", 21)) {

			DBG("system resume from low power mode");

			for (cb = g_registered_resume; cb; cb = cb->next) {
					 enter_lpm_cb_t func = cb->data;
					 func();
			}

			if (-1 == g_lockfd) {
				get_suspend_lock();
			}

			break;
		}

		pmsg += slen;
	}

	return TRUE;
}

static void lpm_udev_start(void)
{
	GIOChannel *channel;

	if (udev_monitor_enable_receiving(udev_mon) < 0) {
		ofono_error("Failed to enable udev monitor");
		return;
	}

	g_fd = udev_monitor_get_fd(udev_mon);

	channel = g_io_channel_unix_new(g_fd);
	if (channel == NULL)
		return;

	udev_watch = g_io_add_watch(channel,
				    G_IO_IN | G_IO_ERR | G_IO_HUP | G_IO_NVAL,
				    misc_event, NULL);

	g_io_channel_unref(channel);

	get_suspend_lock();
}

int lpm_udev_init(void)
{
	connection = ofono_dbus_get_connection();

	udev_ctx = udev_new();
	if (udev_ctx == NULL) {
		ofono_error("Failed to create udev context");
		return -EIO;
	}

	udev_mon = udev_monitor_new_from_netlink(udev_ctx, "udev");
	if (udev_mon == NULL) {
		ofono_error("Failed to create udev monitor");
		udev_unref(udev_ctx);
		udev_ctx = NULL;
		return -EIO;
	}

	udev_monitor_filter_add_match_subsystem_devtype(udev_mon, "wake_uevent", NULL);

	udev_monitor_filter_update(udev_mon);

	lpm_udev_start();

	return 0;
}

void lpm_udev_exit(void)
{
	GSList *list;
	// release the inhibitor lock
	if (-1 != g_lockfd) {
		close(g_lockfd);
		g_lockfd = -1;
	}

	if (udev_watch > 0)
		g_source_remove(udev_watch);

	if (udev_ctx == NULL)
		return;

	udev_monitor_filter_remove(udev_mon);
	g_slist_free(g_registered_sleep);
	g_slist_free(g_registered_resume);
	g_registered_sleep = NULL;
	g_registered_resume = NULL;
	udev_monitor_unref(udev_mon);
	udev_unref(udev_ctx);
	g_fd = -1;
}
