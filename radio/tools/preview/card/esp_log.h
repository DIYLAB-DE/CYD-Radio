#ifndef ESP_LOG_H
#define ESP_LOG_H

// The tests cause every error many times, its message is not wanted

#define ESP_LOGI(tag, ...) ((void)tag)
#define ESP_LOGW(tag, ...) ((void)tag)
#define ESP_LOGE(tag, ...) ((void)tag)

#endif // ESP_LOG_H
