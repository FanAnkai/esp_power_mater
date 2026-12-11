#include "main.h"

const static struct {
    int shuntResistor;  //分流电阻，mΩ
    int currentLSB;     //电流分辨率，uA
    int calRegister;    //校准寄存器值
    int currentMAX;     //电流最大值，A
} CalTab[] = {
    {1,4000,1280, 128},
    {1,2000,2560, 64},
    {1,1000,5120, 32},
    {2,4000,640,  128},
    {2,2000,1280, 64},
    {2,1000,2560, 32},
    {10,400,1280, 8},
    {10,200,2560, 4},
    {10,100,5120, 2},
};

static avg_t avg_mv;
static avg_t avg_ma10;

void i2c_init(void)
{
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        #ifdef CONFIG_LCD
        .sda_io_num = 19,
        .scl_io_num = 18,
        #else
        .sda_io_num = 1,
        .scl_io_num = 0,
        #endif
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = 400000,
    };

    i2c_param_config(0, &conf);
    
    ESP_ERROR_CHECK(i2c_driver_install(0, conf.mode, 0, 0, 0));
}

static esp_err_t ina226_register_read(uint8_t reg_addr, uint16_t *data)
{
    uint8_t buf[2] = {0};
    
    esp_err_t ret = i2c_master_write_read_device(0, INA226_ADDR, &reg_addr, 1, buf, 2, 10);
    if (ret != ESP_OK) {
        Printf("read %02X failed\n",reg_addr);
        return ret;
    }

    *data=buf[0]<<8|buf[1];

    return ESP_OK;
}

static esp_err_t ina226_register_write(uint8_t reg_addr, uint16_t data)
{
    uint8_t write_buf[3] = {reg_addr, data>>8, data&0xFF};

    esp_err_t ret = i2c_master_write_to_device(0, INA226_ADDR, write_buf, sizeof(write_buf), 10);
    if (ret != ESP_OK) {
        Printf("write %02X failed\n",reg_addr);
        return ret;
    }

    return ESP_OK;
}


//获取电压，mV
int ina226_get_voltage(void)
{
    uint16_t data = 0;
    ina226_register_read(INA226_REG_BV, &data);
    return data * 125 / 100;
}

//获取电流，mA
int ina226_get_current(int *dir)
{
    int16_t data = 0;
    int row = mvar.cal_idx;
    if(row<0 || row>=CAL_ROW_NUM){
        row=0;
    }
    int lsb = CalTab[row].currentLSB;
    ina226_register_read(INA226_REG_CUR, (uint16_t*)&data);
    if(data<=2 && data>=-2){
        data=0;
    }
    data+=mvar.cal.zero[row];
    if(data<0){
        *dir=-1;
        data=0-data;
    }else if(data>0){
        *dir=1;
    }else{
        *dir=0;
    }
    mvar.msr.raw_mA10 = (data * lsb + 50) / 100;
    return data * lsb / 1000;
}

//获取功率，mW
int ina226_get_power(void)
{
    uint16_t data = 0;
    ina226_register_read(INA226_REG_PWR, &data);
    return data * CalTab[mvar.cal_idx].currentLSB * 25 / 1000;
    return 0;
}


//获取ID
int ina226_get_id(void)
{
    uint16_t id = 0;
    
    ina226_register_read(INA226_REG_ID, &id);
    Printf("id:%04X\n",id);
    
    return id;
}

//设置校准值
int ina226_set_cal(void)
{
    uint16_t data;
    
    //10mΩ 量程为 2/4/8A，其它电阻为 32/64/128A
    if (mvar.store.res == 10) {
        if (mvar.store.range <= 2) {
            mvar.store.range = 2;
        } else if (mvar.store.range <= 4) {
            mvar.store.range = 4;
        } else {
            mvar.store.range = 8;
        }
    } else {
        if (mvar.store.range <= 32) {
            mvar.store.range = 32;
        } else if (mvar.store.range <= 64) {
            mvar.store.range = 64;
        } else {
            mvar.store.range = 128;
        }
    }
    
    for (int i=0;i<ASIZE(CalTab);i++){
        if (CalTab[i].shuntResistor == mvar.store.res
            && CalTab[i].currentMAX == mvar.store.range) {
            data = (uint16_t)CalTab[i].calRegister;
            mvar.cal_idx = i;
            ina226_register_write(INA226_REG_CAL, data);
            break;
        }
    }
    //切换量程/校准后清空滑动平均，避免旧档位数据残留
    avg_reset(&avg_mv);
    avg_reset(&avg_ma10);
    return 0;
}


int ina226_init(void)
{
    i2c_init();

    if (ina226_get_id() != INA226_ID_NUM) {
        Printf("Not find ina226\n");
        return -1;
    }

    ina226_register_write(INA226_REG_CONF, 0x456F); //AGV:16*CT:1.1ms
    ina226_set_cal();

    return 0;
}

static inline int cal_volt_raw(int i)
{
    if(!mvar.cal.volt[i].raw){
        return volt_cal_point[i];
    }else{
        return mvar.cal.volt[i].raw;
    }
}

static inline int cal_curt_raw(const int *points, int i)
{
    if(!mvar.cal.curt[i].raw){
        return points[i];
    }else{
        return mvar.cal.curt[i].raw;
    }
}


int get_cal_volt(int mV)
{
    int a=0,b=0;
    for(int i=0;i<ASIZE(mvar.cal.volt);i++){
        if(mV<cal_volt_raw(i)){
            b=i;
            break;
        }
        a=i;
        b=i;
    }
    if(mvar.cal.volt[a].val==mvar.cal.volt[b].val){
        return mV*mvar.cal.volt[a].val;
    }else{
        if(!mvar.cal.volt[a].raw){
            return mV*mvar.cal.volt[b].val;
        }else if(!mvar.cal.volt[b].raw){
            return mV*mvar.cal.volt[a].val;
        }else{
            float cal=(mvar.cal.volt[b].val-mvar.cal.volt[a].val)*(mV-cal_volt_raw(a))/(cal_volt_raw(b)-cal_volt_raw(a));
            cal=mvar.cal.volt[a].val+cal;
            return mV*cal;
        }
    }
}

int get_cal_curt(int mA)
{
    int len=0;
    const int *points=curt_cal_points(&len);
    int a=0,b=0;
    for(int i=0;i<len;i++){
        if(mA<cal_curt_raw(points,i)){
            b=i;
            break;
        }
        a=i;
        b=i;
    }
    if(mvar.cal.curt[a].val==mvar.cal.curt[b].val){
        return mA*mvar.cal.curt[a].val;
    }else{
        if(!mvar.cal.curt[a].raw){
            return mA*mvar.cal.curt[b].val;
        }else if(!mvar.cal.curt[b].raw){
            return mA*mvar.cal.curt[a].val;
        }else{
            float cal=(mvar.cal.curt[b].val-mvar.cal.curt[a].val)*(mA-cal_curt_raw(points,a))/(cal_curt_raw(points,b)-cal_curt_raw(points,a));
            cal=mvar.cal.curt[a].val+cal;
            return mA*cal;
        }
    }
}

void ina226_run(void)
{
    int dir;
    int v=ina226_get_voltage();
    int a=ina226_get_current(&dir);
    mvar.msr.raw_mV=v;
    mvar.msr.raw_mA=a;
    mvar.msr.mV_inst=get_cal_volt(v);
    mvar.msr.mA_inst=get_cal_curt(a);
    int mA10_inst;
    if(a){
        mA10_inst=(int)((float)mvar.msr.raw_mA10*mvar.msr.mA_inst/a+0.5f);
    }else{
        mA10_inst=mvar.msr.raw_mA10;
    }
    mvar.msr.mV=avg_update(&avg_mv, mvar.msr.mV_inst, mvar.store.avg_num);
    int mA10_avg=avg_update(&avg_ma10, mA10_inst*dir, mvar.store.avg_num);
    if(mA10_avg<0){
        mvar.msr.dir=-1;
        mvar.msr.mA10=-mA10_avg;
    }else{
        mvar.msr.dir=1;
        mvar.msr.mA10=mA10_avg;
    }
    mvar.msr.mA=mvar.msr.mA10/10;
    int mA10_disp=(mvar.msr.dir<0) ? 0 : mvar.msr.mA10;
    if(mvar.store.range<=2){
        mvar.msr.mW=(int)((long long)mvar.msr.mV*mA10_disp/10000);
    }else{
        mvar.msr.mW=mvar.msr.mV*(mA10_disp/10)/1000;
    }
    if(mvar.msr.mA>mvar.msr.max_mA){
        mvar.msr.max_mA=mvar.msr.mA;
    }
    if(mvar.msr.mW>mvar.msr.max_mW){
        mvar.msr.max_mW=mvar.msr.mW;
    }
    #ifndef CONFIG_LCD
    hist_data_update(0,mvar.msr.mA);
    #endif
}

void ina226_timer_fun(unsigned long data)
{
    ina226_run();
    mod_timer(&mvar.ina_timer, jiffies+50);
}


void ina226_task(void *param)
{
    while (1) {
        ina226_run();
        vTaskDelay(50);
    }
}

