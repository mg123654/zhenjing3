#ifndef APP_PRAM_H
#define APP_PRAM_H
#include <stdbool.h>
#include <stdint.h>

/* 《点灼振镜原理说明书 V1.2》§3、§5、附录 A。网格维度决定存储布局。 */
#define PRAM_GRID_SIZE 81U
#define PRAM_DEFAULTS { .z_ref_mm = 1000.0f, .angle_max_deg = 22.0f, \
                        .grid_step_mm = 10.0f, .delta_lsb_mm = 0.001f }

typedef struct {
    float center_x_mm, center_y_mm;
    float work_half_mm; /* 参考面工作半幅，0 表示未指定 */
    /* 以下为当前驱动和校正表格式约定，只读。 */
    float z_ref_mm, angle_max_deg, grid_step_mm, delta_lsb_mm;
} pram_t;

/* 只读视图，地址在启动和在线更新时均保持不变。 */
extern const pram_t *const g_pram;

/* 启动时先挂载共享 fdb 分区再加载参数，无有效记录则使用默认值。 */
bool pram_init(void);
uint8_t pram_read_cmd(uint8_t argc, const uint8_t *argv, uint8_t *reply, uint8_t capacity);
uint8_t pram_write_cmd(uint8_t argc, const uint8_t *argv, uint8_t *reply, uint8_t capacity);
#endif
