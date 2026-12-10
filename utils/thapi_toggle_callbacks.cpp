#include "xprof_utils.hpp"
#include <metababel/metababel.h>
#include <unordered_map>
#include <unordered_set>

struct data_s {
  std::unordered_set<hpt_t> auto_stop_seen;
  std::unordered_map<hpt_t, bool> tracing_enabled;
};
typedef struct data_s data_t;

static void btx_initialize_component(void **usr_data) { *usr_data = new data_t; }

static void btx_finalize_component(void *usr_data) { delete static_cast<data_t *>(usr_data); }

static void thapi_auto_stop_callback(void *btx_handle,
                                     void *usr_data,
                                     int64_t ts,
                                     const char *hostname,
                                     int64_t vpid,
                                     int64_t vtid) {
  auto *data = static_cast<data_t *>(usr_data);
  hpt_t key{hostname, vpid, vtid};
  /* If we have seen the auto_stop of this thread before, we ignore it. */
  if (!data->auto_stop_seen.insert(key).second)
    return;
  /* Otherwise, we stop tracing. */
  data->tracing_enabled[key] = false;
}

static void thapi_start_callback(void *btx_handle,
                                 void *usr_data,
                                 int64_t ts,
                                 const char *hostname,
                                 int64_t vpid,
                                 int64_t vtid) {
  static_cast<data_t *>(usr_data)->tracing_enabled[hpt_t{hostname, vpid, vtid}] = true;
}

static void thapi_stop_callback(void *btx_handle,
                                void *usr_data,
                                int64_t ts,
                                const char *hostname,
                                int64_t vpid,
                                int64_t vtid) {
  static_cast<data_t *>(usr_data)->tracing_enabled[hpt_t{hostname, vpid, vtid}] = false;
}

static void push_downstream(void *btx_handle, void *usr_data, const bt_message *msg) {
  bool push_msg = true;

  if (bt_message_get_type(msg) == BT_MESSAGE_TYPE_EVENT) {
    const bt_event *event = bt_message_event_borrow_event_const(msg);
    const bt_field *ccf = bt_event_borrow_common_context_field_const(event);
    const bt_field *vpid =
        ccf ? bt_field_structure_borrow_member_field_by_name_const(ccf, "vpid") : nullptr;
    const bt_field *vtid =
        ccf ? bt_field_structure_borrow_member_field_by_name_const(ccf, "vtid") : nullptr;

    /* Each trace (one per host) carries its own hostname in its environment. */
    const bt_trace *trace = bt_stream_borrow_trace_const(bt_event_borrow_stream_const(event));
    const bt_value *hostname =
        bt_trace_borrow_environment_entry_value_by_name_const(trace, "hostname");

    /* Events we cannot attribute to a thread are not subject to toggling. */
    if (vpid && vtid && hostname) {
      process_id_t vpid_v = bt_field_integer_signed_get_value(vpid);
      thread_id_t vtid_v = bt_field_integer_signed_get_value(vtid);
      auto &tracing_enabled = static_cast<data_t *>(usr_data)->tracing_enabled;
      hpt_t key{bt_value_string_get(hostname), vpid_v, vtid_v};
      /* A thread with no toggle event yet is not traced. find() rather than
       * operator[], so that looking it up does not add it to the map. */
      auto it = tracing_enabled.find(key);
      push_msg = it != tracing_enabled.end() && it->second;
    }
  }

  if (push_msg) {
    btx_push_message(btx_handle, msg);
  } else {
    bt_message_put_ref(msg);
  }
}

void btx_register_usr_callbacks(void *btx_handle) {
  btx_register_callbacks_initialize_component(btx_handle, &btx_initialize_component);
  btx_register_callbacks_lttng_ust_toggle_auto_stop(btx_handle, &thapi_auto_stop_callback);
  btx_register_callbacks_lttng_ust_toggle_start(btx_handle, &thapi_start_callback);
  btx_register_callbacks_lttng_ust_toggle_stop(btx_handle, &thapi_stop_callback);
  btx_register_callbacks_finalize_component(btx_handle, &btx_finalize_component);

  btx_register_on_downstream_message_callback(btx_handle, &push_downstream);
}
