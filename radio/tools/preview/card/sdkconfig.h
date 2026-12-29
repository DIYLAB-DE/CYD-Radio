#ifndef SDKCONFIG_H
#define SDKCONFIG_H

// The settings of the firmware that concern the file system, so that names and errors are the same on the computer

#define CONFIG_FATFS_VOLUME_COUNT                1
#define CONFIG_FATFS_LFN_HEAP                    1
#define CONFIG_FATFS_CODEPAGE                    850
#define CONFIG_FATFS_MAX_LFN                     255
#define CONFIG_FATFS_API_ENCODING_UTF_8          1
#define CONFIG_FATFS_FS_LOCK                     0
#define CONFIG_FATFS_TIMEOUT_MS                  10000
#define CONFIG_FATFS_PER_FILE_CACHE              1
#define CONFIG_FATFS_USE_STRFUNC_NONE            1
#define CONFIG_FATFS_DONT_TRUST_FREE_CLUSTER_CNT 0
#define CONFIG_FATFS_DONT_TRUST_LAST_ALLOC       0
#define CONFIG_FATFS_USE_FASTSEEK                0
#define CONFIG_FATFS_USE_LABEL                   0
#define CONFIG_FATFS_USE_DYN_BUFFERS             0
#define CONFIG_WL_SECTOR_SIZE                    512
#define portTICK_PERIOD_MS                       1

#endif // SDKCONFIG_H
