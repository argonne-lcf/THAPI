#include <babeltrace2/babeltrace.h>
#include <metababel/metababel.h>
#include <sstream>
#include <string>
#include <unordered_set>

struct allow_s {
  std::unordered_set<std::string> names;
};
using allow_t = struct allow_s;

static void initialize_component_callback(void **usr_data) { *usr_data = new allow_t; }

static void finalize_component_callback(void *usr_data) { delete static_cast<allow_t *>(usr_data); }

static void read_params_callback(void *usr_data, btx_params_t *usr_params) {
  auto *data = static_cast<allow_t *>(usr_data);
  std::stringstream ss{usr_params->allow};
  std::string name;
  while (std::getline(ss, name, ','))
    if (!name.empty())
      data->names.insert(name);
}

static void on_downstream_message_callback(void *handle, void *usr_data, const bt_message *msg) {
  auto *data = static_cast<allow_t *>(usr_data);

  if (bt_message_get_type(msg) == BT_MESSAGE_TYPE_EVENT) {
    const bt_event *event = bt_message_event_borrow_event_const(msg);
    // Every event class is assumed to have a name.
    const char *name = bt_event_class_get_name(bt_event_borrow_class_const(event));
    if (!data->names.count(name)) {
      bt_message_put_ref(msg); // drop
      return;
    }
  }
  btx_push_message(handle, msg); // forward
}

void btx_register_usr_callbacks(void *btx_handle) {
  btx_register_callbacks_initialize_component(btx_handle, &initialize_component_callback);
  btx_register_callbacks_read_params(btx_handle, &read_params_callback);
  btx_register_callbacks_finalize_component(btx_handle, &finalize_component_callback);
  btx_register_on_downstream_message_callback(btx_handle, &on_downstream_message_callback);
}
