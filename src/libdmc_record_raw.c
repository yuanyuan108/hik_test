#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "libdmc.h"
#include "libdmc_record_raw.h"

#define MAX_FILE_NAME  50
#define RECORD_DIR "/mnt/Vlc_exec"
#define RECORD_DURATION_US (60ULL * 1000ULL * 1000ULL)

struct _record_file_info
{
    unsigned int printed;
    unsigned int started;
    unsigned int stopped;
    FILE *fp;
    char file_name[MAX_FILE_NAME];
    unsigned long long start_pts;
};

static struct _record_file_info *g_record_files = NULL;
static unsigned int g_max_num = 0;
static unsigned int g_record_enabled = 0;

static int _record_all_stopped(void)
{
    int i;

    if (!g_record_files)
    {
        return 1;
    }

    for (i = 0; i < g_max_num; i++)
    {
        if (g_record_files[i].started && !g_record_files[i].stopped)
        {
            return 0;
        }
    }

    return 1;
}

static int _record_input_fn(int media_chn,
        int media_type,
        int media_subtype,
        unsigned long long frame_pts,
        unsigned char *frame_data,
        int frame_len,
        int frame_end_flag)
{
    unsigned int ret;

    if (media_chn < 0 || media_chn >= g_max_num)
    {
        printf("Error: libpes, max channel num is %d!\n", media_chn);
        return 0;
    }

    if (!g_record_enabled)
    {
        return 0;
    }

    if (g_record_files[media_chn].stopped)
    {
        return 0;
    }

    if (!g_record_files[media_chn].started)
    {
        /*
         * 编码器给每帧码流都带了PTS时间戳，单位是微秒。
         * 记录第一帧PTS，后面用当前PTS减去起始PTS，达到60秒就停止写文件。
         */
        g_record_files[media_chn].start_pts = frame_pts;
        g_record_files[media_chn].started = 1;
    }

    if (frame_pts - g_record_files[media_chn].start_pts >= RECORD_DURATION_US)
    {
        if (g_record_files[media_chn].fp)
        {
            fclose(g_record_files[media_chn].fp);
            g_record_files[media_chn].fp = NULL;
        }

        g_record_files[media_chn].stopped = 1;
        if (_record_all_stopped())
        {
            g_record_enabled = 0;
        }

        printf("Record channel %d finished, saved in %s\n",
                media_chn, g_record_files[media_chn].file_name);
        return 0;
    }

    if (g_record_files[media_chn].fp == NULL)
    {
        if (media_type == DMC_MEDIA_TYPE_H264)
        {
            snprintf(g_record_files[media_chn].file_name, MAX_FILE_NAME, RECORD_DIR "/chan_%d.h264", media_chn);
        }
        else if (media_type == DMC_MEDIA_TYPE_H265)
        {
            snprintf(g_record_files[media_chn].file_name, MAX_FILE_NAME, RECORD_DIR "/chan_%d.h265", media_chn);
        }
        else if (media_type == DMC_MEDIA_TYPE_AUDIO)
        {
            snprintf(g_record_files[media_chn].file_name, MAX_FILE_NAME, RECORD_DIR "/chan_%d.data", media_chn);
        }
        else if (media_type == DMC_MEDIA_TYPE_MJPEG)
        {
            snprintf(g_record_files[media_chn].file_name, MAX_FILE_NAME, RECORD_DIR "/chan_%d.mjpeg", media_chn);
        }

        g_record_files[media_chn].fp = fopen(g_record_files[media_chn].file_name, "wb+");
        if (!g_record_files[media_chn].fp)
        {
            printf("Error: open file %s failed\n", g_record_files[media_chn].file_name);
            g_record_files[media_chn].stopped = 1;
            g_record_enabled = 0;
            return -1;
        }
    }

    ret = fwrite(frame_data, 1, frame_len, g_record_files[media_chn].fp);
    if (ret < frame_len)
    {
        printf("Error: write file %s fail, <%d> <%d>\n", g_record_files[media_chn].file_name, ret, frame_len);
        g_record_files[media_chn].stopped = 1;
        g_record_enabled = 0;
        return -1;
    }

    if (!g_record_files[media_chn].printed)
    {
        printf("Save stream in %s\n", g_record_files[media_chn].file_name);
        g_record_files[media_chn].printed = 1;
    }

    return 0;
}

int dmc_record_subscribe(int max_channel)
{
    int i;

    if (g_record_files)
    {
        dmc_record_unsubscribe();
    }

    g_record_files = malloc(sizeof(struct _record_file_info) * max_channel);
    if (!g_record_files)
    {
        printf("Error: insufficient space for stream record\n");
        return -1;
    }

    memset(g_record_files, 0, sizeof(struct _record_file_info) * max_channel);

    g_max_num = max_channel;
    g_record_enabled = 0;

    /*
     * 主取流线程送进DMC的是H264/H265码流，不是JPEG。
     * 录像要订阅和VLC预览同一份编码码流，这样才能持续写出视频文件。
     */
    dmc_subscribe("RECORD", DMC_MEDIA_TYPE_H264 | DMC_MEDIA_TYPE_H265, _record_input_fn);

    return 0;
}

int dmc_record_unsubscribe(void)
{
    int i;

    g_record_enabled = 0;
    dmc_unsubscribe("RECORD",  DMC_MEDIA_TYPE_H264 | DMC_MEDIA_TYPE_H265 | DMC_MEDIA_TYPE_AUDIO | DMC_MEDIA_TYPE_MJPEG);

    for (i = 0; i < g_max_num; i++)
    {
        if (g_record_files[i].fp)
        {
            fclose(g_record_files[i].fp);
            g_record_files[i].fp = NULL;
        }
    }

    if (g_record_files)
    {
        free(g_record_files);
        g_record_files = NULL;
    }

    return 0;
}

int dmc_record_start(void)
{
    int i;

    if (!g_record_files)
    {
        printf("Error: record module is not subscribed\n");
        return -1;
    }

    if (g_record_enabled)
    {
        printf("Record is already running\n");
        return 0;
    }

    /*
     * 每次按键触发都重新录一段1分钟视频。
     * 清掉上一轮状态，下一帧码流到来时会重新打开文件并从0开始覆盖写。
     */
    for (i = 0; i < g_max_num; i++)
    {
        if (g_record_files[i].fp)
        {
            fclose(g_record_files[i].fp);
        }

        memset(&g_record_files[i], 0, sizeof(g_record_files[i]));
    }

    g_record_enabled = 1;
    printf("Device record start, duration 60 seconds\n");
    return 0;
}

int dmc_record_is_recording(void)
{
    /*
     * 按键触发后到60秒录像完成前都认为处于录像状态。
     * 这样LED会在按下后立即常亮，而不是等第一帧真正写入后才常亮。
     */
    return g_record_enabled ? 1 : 0;
}
