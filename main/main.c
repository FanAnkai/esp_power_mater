
#include "main.h"

meter_var_t mvar;

store_t defaults={
    .low_volt=5000,
    .over_curt=30000,
    .over_temp=80,
    .voice=5,
    .res=10,
    .range=8,
    .main=0,
    .rotate=0,
    .lang=languageCN,
    .avg_num=100,
#ifdef CONFIG_LCD
    .low_volt_off=5000,
    .over_curt_off=50000,
#else
    .contrast=contrastMid,
#endif
#ifdef CONFIG_ESC
    .hz=1000,
#endif
};

#ifdef CONFIG_ESC
const int hz_list[]={100,200,500,1000,2000,5000,10000,20000,30000,40000,50000};
const int hz_list_len = ASIZE(hz_list);
int hz_list_id(int hz)
{
    for(int i=0;i<ASIZE(hz_list);i++){
        if(hz_list[i]==hz){
            return i;
        }
    }
    return -1;
}
#endif

const int volt_cal_point[]={5000,10000,15000,20000};    //mV

const int *curt_cal_points(int *len)
{
#ifdef CONFIG_80V
    static const int points[]={1000,2000,5000,10000,20000,50000};
    *len=ASIZE(points);
    return points;
#else
    //电流增益各量程共用一套，小量程只显示可达的点
    static const int points[CAL_POINT_NUM]={1000,2000,3000,4000,5000,6000,7000,8000};
    *len=CAL_POINT_NUM;
    if(mvar.store.res==10){
        if(mvar.store.range<2){
            *len=2;
        }else if(mvar.store.range<CAL_POINT_NUM){
            *len=mvar.store.range;
        }
    }
    return points;
#endif
}

//电量统计，1秒执行一次
void elec_timer_fun(unsigned long data)
{
    static int mW=0;
    mW+=mvar.msr.mW;
    if(mW>=3600){
        mvar.msr.mWH+=mW/3600;
        mW%=3600;
        save_mWH();
    }
    mod_timer(&mvar.elec_timer, jiffies+HZ);
}

#ifdef CONFIG_IDF_TARGET_ESP32C3
void temp_timer_fun(unsigned long data)
{
    temperature_sensor_get_celsius(mvar.temp_handle, &mvar.temp);
    
    mod_timer(&mvar.temp_timer, jiffies+HZ);
}

void temp_init(void)
{
    temperature_sensor_config_t temp_sensor = TEMPERATURE_SENSOR_CONFIG_DEFAULT(0, 80);
    ESP_ERROR_CHECK(temperature_sensor_install(&temp_sensor, &mvar.temp_handle));
    ESP_ERROR_CHECK(temperature_sensor_enable(mvar.temp_handle));

    setup_timer(&mvar.temp_timer, temp_timer_fun, 0);
    mod_timer(&mvar.temp_timer, jiffies+HZ);
}
#endif

int nvram_set_data(char *name, void *data, int len)
{
	int ret=-1;
	nvs_handle_t nvram;
	esp_err_t err=nvs_open("nvram", NVS_READWRITE, &nvram);
	if(err!=ESP_OK){
		Printf("nvs_open:%s(%X)\n", esp_err_to_name(err),err);
		return -1;
	}

	err=nvs_set_blob(nvram, name, data, len);
	if(err!=ESP_OK){
		Printf("nvs_set_blob %s:%s(%X)\n", name,esp_err_to_name(err),err);
		goto out;
	}
	
	err=nvs_commit(nvram);
	if(err!=ESP_OK){
		Printf("nvs_commit:%s(%X)\n", esp_err_to_name(err),err);
		goto out;
	}
	ret=0;
	
out:
	nvs_close(nvram);
	return ret;
}

int nvram_get_data(char *name, void *data, int *size)
{
	int ret=-1;
	nvs_handle_t nvram;
	esp_err_t err=nvs_open("nvram", NVS_READONLY, &nvram);
	if(err!=ESP_OK){
		Printf("nvs_open:%s(%X)\n", esp_err_to_name(err),err);
		return -1;
	}
	err=nvs_get_blob(nvram, name, data, (size_t *)size);
	if(err!=ESP_OK){
		Printf("nvs_get_blob %s:%s(%X)\n", name,esp_err_to_name(err),err);
		goto out;
	}
	ret=0;
	
out:
	nvs_close(nvram);
	return ret;
}


int nvram_set_int(char *name, int val)
{
	int ret=-1;
	nvs_handle_t nvram;
	esp_err_t err=nvs_open("nvram", NVS_READWRITE, &nvram);
	if(err!=ERR_OK){
		Printf("nvs_open:%s(%X)\n",esp_err_to_name(err),err);
		return -1;
	}

	err=nvs_set_i32(nvram, name, val);
	if(err!=ERR_OK){
		Printf("nvs_set_i32 %s:%s(%X)\n",name,esp_err_to_name(err),err);
		goto out;
	}
	
	err=nvs_commit(nvram);
	if(err!=ERR_OK){
		Printf("nvs_commit:%s(%X)\n",esp_err_to_name(err),err);
		goto out;
	}
	ret=0;
	
out:
	nvs_close(nvram);
	return ret;
}

int nvram_get_int(char *name, int *val)
{
	int ret=-1;
	nvs_handle_t nvram;
	esp_err_t err=nvs_open("nvram", NVS_READONLY, &nvram);
	if(err!=ERR_OK){
		Printf("nvs_open:%s(%X)\n",esp_err_to_name(err),err);
		return -1;
	}
	err=nvs_get_i32(nvram, name, (int32_t *)val);
	if(err!=ERR_OK){
		goto out;
	}
	ret=0;
	
out:
	nvs_close(nvram);
	return ret;
}

void save(void)
{
    nvram_set_data("store", &mvar.store, sizeof(mvar.store));
}

void save_cal(void)
{
    nvram_set_data("cal", &mvar.cal, sizeof(mvar.cal));
}

void save_mWH(void)
{
    nvram_set_int("mWH", mvar.msr.mWH);
}


void hist_data_init(void)
{
    hist_data_t *data=&mvar.hist;

    data->lv[0].div=50;     //50ms
    data->lv[1].div=100;    //100ms
    data->lv[2].div=200;    //200ms
    data->lv[3].div=500;    //500ms
    data->lv[4].div=1000;   //1S
    data->lv[5].div=5000;   //5S
    data->lv[6].div=10000;  //10S
    data->lv[7].div=60000;  //60S
    data->lv[8].div=120000; //120S
}

void hist_data_update(int lv, int mA)
{
    hist_data_t *data=&mvar.hist;
    hist_level_t *lv_t=&data->lv[lv];
    
    lv_t->list[lv_t->len++]=mA;
    
    if(lv_t->len==HDATA_SIZE){
        lv_t->len-=HDATA_DROP;
        memmove(lv_t->list,lv_t->list+HDATA_DROP,(HDATA_SIZE-HDATA_DROP)*4);
    }
    
    if(lv+1<HDATA_LV){
        lv_t->sum+=mA;
        lv_t->cnt++;
        lv_t->acc+=lv_t->div;
        int next_div=data->lv[lv+1].div;
        if(lv_t->acc>=next_div){
            lv_t->acc-=next_div;
            int sum=lv_t->sum/lv_t->cnt;
            lv_t->sum=0;
            lv_t->cnt=0;
            hist_data_update(lv+1, sum);
        }
    }
}

void key_handler_fun(int event)
{
    #ifdef CONFIG_LCD
    lcd_view_key_handler(event);
    #else
    oled_view_key_handler(event);
    #endif
}


//调节统计值，dir>0 加，dir<0 减；1~20 步进 1，20 以上步进 10
void avg_step(int dir)
{
    int v=mvar.store.avg_num;

    if(dir>0){
        if(v<20){
            v++;
        }else{
            v+=10;
        }
        if(v>AVG_MAX){
            v=AVG_MAX;
        }
    }else{
        if(v<=20){
            v--;
        }else if(v<30){
            v=20;
        }else{
            v-=10;
        }
        if(v<1){
            v=1;
        }
    }
    mvar.store.avg_num=v;
}

//长按后每50ms连续调节
void avg_run_check(void)
{
    if(mvar.avg_run_dir==0){
        return;
    }
    int key=mvar.avg_run_dir>0 ? keyNumRight : keyNumLeft;
    if(mvar.keys[key].state!=keyStateDownedLong){
        mvar.avg_run_dir=0;
        return;
    }
    if(time_after(jiffies, mvar.avg_run_tm+50)){
        mvar.avg_run_tm=jiffies;
        avg_step(mvar.avg_run_dir);
    }
}

void show_timer_fun(unsigned long data)
{
    avg_run_check();
#ifdef CONFIG_LCD
    lcd_view_main_update();
#else
    mvar.view();
#endif
    mod_timer(&mvar.show_timer, jiffies+50);
}


char *time_str(void)
{
    time_t now;
    struct tm tm;
    static char str[16]={0};
    
    time(&now);
    localtime_r(&now, &tm);
    #ifdef CONFIG_LCD
    snprintf(str, sizeof(str), "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
    #else
    snprintf(str, sizeof(str), "%02d:%02d", tm.tm_min, tm.tm_sec);
    #endif

    return str;
}

char *voltage_str(void)
{
    static char S[16]={0};
    snprintf(S,sizeof(S),"%.2fV",(double)mvar.msr.mV/1000);
    return S;
}

char *current_str(int mA)
{
    static char S[16]={0};
#ifdef CONFIG_LCD
    if(mA>=1000){
        snprintf(S,sizeof(S),"%s%.2fA",mvar.msr.dir==-1?"-":"",(double)mA/1000);
    } else {
        snprintf(S,sizeof(S),"%s%dmA",mvar.msr.dir==-1?"-":"",mA);
    }
#else
    if(mA>=1000){
        snprintf(S,sizeof(S),"%.2fA",(double)mA/1000);
    } else {
        snprintf(S,sizeof(S),"%dmA",mA);
    }
#endif
    return S;
}

static char *current_ma_str(int mA10, int dir)
{
    static char S[16]={0};
    const char *sign=dir==-1?"-":"";
    int a=mA10<0?-mA10:mA10;

    if(a<10000){
        snprintf(S,sizeof(S),"%s%.1fmA",sign,(double)a/10);
    }else{
        snprintf(S,sizeof(S),"%s%dmA",sign,(a+5)/10);
    }
    return S;
}

static char *current_a_str(int mA, int dir)
{
    static char S[16]={0};
    const char *sign=dir==-1?"-":"";
    int a=mA<0?-mA:mA;

    snprintf(S,sizeof(S),"%s%.3fA",sign,(double)a/1000);
    return S;
}

//<=2A 档：0.0mA~999.9mA，>=1000mA 显示整数；>2A 档：x.xxxA
char *current_str_dec(void)
{
    if(mvar.store.range<=2){
        return current_ma_str(mvar.msr.mA10, mvar.msr.dir);
    }
    return current_a_str(mvar.msr.mA, mvar.msr.dir);
}

//零点校准显示，同样使用滑动平均值
char *current_raw_str_dec(void)
{
    return current_ma_str(mvar.msr.mA10, mvar.msr.dir);
}

//电流校准显示：所有量程统一用 mA，0.1mA 分辨率
char *current_cal_str(void)
{
    static char S[16]={0};
    const char *sign=mvar.msr.dir==-1?"-":"";
    int a=mvar.msr.mA10<0?-mvar.msr.mA10:mvar.msr.mA10;

    snprintf(S,sizeof(S),"%s%.1fmA",sign,(double)a/10);
    return S;
}

//主界面电流，负值按 0 显示
char *current_str_main(void)
{
    if(mvar.msr.dir<0){
        if(mvar.store.range<=2){
            return current_ma_str(0, 0);
        }
        return current_a_str(0, 0);
    }
    if(mvar.store.range<=2){
        return current_ma_str(mvar.msr.mA10, 0);
    }
    return current_a_str(mvar.msr.mA, 0);
}

void avg_reset(avg_t *a)
{
    memset(a,0,sizeof(*a));
}

int avg_update(avg_t *a, int v, int num)
{
    //先做3点中值，滤掉单次跳变
    a->med[2]=a->med[1];
    a->med[1]=a->med[0];
    a->med[0]=v;
    if(a->med_cnt<3){
        a->med_cnt++;
    }
    if(a->med_cnt==1){
        v=a->med[0];
    }else if(a->med_cnt==2){
        v=(a->med[0]+a->med[1])/2;
    }else{
        int x=a->med[0];
        int y=a->med[1];
        int z=a->med[2];
        int t;
        if(x>y){t=x;x=y;y=t;}
        if(y>z){t=y;y=z;z=t;}
        if(x>y){t=x;x=y;y=t;}
        v=y;
    }

    if(num<1){
        num=1;
    }
    if(num>AVG_MAX){
        num=AVG_MAX;
    }
    if(a->num!=num){
        int med0=a->med[0];
        int med1=a->med[1];
        int med2=a->med[2];
        int med_cnt=a->med_cnt;
        avg_reset(a);
        a->med[0]=med0;
        a->med[1]=med1;
        a->med[2]=med2;
        a->med_cnt=med_cnt;
        a->num=num;
    }
    if(a->cnt<num){
        a->buf[a->idx]=v;
        a->sum+=v;
        a->idx++;
        if(a->idx>=num){
            a->idx=0;
        }
        a->cnt++;
        return (int)(a->sum/a->cnt);
    }
    a->sum-=a->buf[a->idx];
    a->buf[a->idx]=v;
    a->sum+=v;
    a->idx++;
    if(a->idx>=num){
        a->idx=0;
    }
    return (int)(a->sum/num);
}

char *power_str(void)
{
    static char S[16]={0};
    snprintf(S,sizeof(S),"%.3fW",(double)mvar.msr.mW/1000);
    return S;
}


char *elec_str(void)
{
    static char W[16]={0};
    if(mvar.msr.mWH>=1000000){
        snprintf(W,sizeof(W),"%dWH",mvar.msr.mWH/1000);
    } else if(mvar.msr.mWH>=100000){
        snprintf(W,sizeof(W),"%.1fWH",(double)mvar.msr.mWH/1000);
    } else if(mvar.msr.mWH>=1000){
        snprintf(W,sizeof(W),"%.2fWH",(double)mvar.msr.mWH/1000);
    } else {
        snprintf(W,sizeof(W),"%dmWH",mvar.msr.mWH);
    }
    return W;
}

void app_main(void *arg)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    struct timeval tv={0};
	tv.tv_sec=0;
	settimeofday(&tv, NULL);

    int size=sizeof(mvar.store);
    if(nvram_get_data("store", &mvar.store, &size)!=ESP_OK
        || size!=sizeof(mvar.store)){
        Printf("set defaults\n");
        mvar.store=defaults;
    }
    if(mvar.store.avg_num<1){
        mvar.store.avg_num=1;
    }
    if(mvar.store.avg_num>AVG_MAX){
        mvar.store.avg_num=AVG_MAX;
    }

    size=sizeof(mvar.cal);
    if(nvram_get_data("cal", &mvar.cal, &size)!=ESP_OK
        || size!=sizeof(mvar.cal)){
        mvar.cal=(calibration_t){0};
        for(int i=0;i<ASIZE(mvar.cal.volt);i++){
            mvar.cal.volt[i].val=1.0;
        }
        for(int i=0;i<CAL_POINT_NUM;i++){
            mvar.cal.curt[i].val=1.0;
        }
    }

    nvram_get_int("mWH",&mvar.msr.mWH);
    
    init_timers_cpu();
    key_init();
#ifdef CONFIG_ESC
    esc_init();
#endif
#ifdef CONFIG_IDF_TARGET_ESP32C3
    temp_init();
#endif

    buzzer_init();
    buzzer_set(buzzerShort);

#ifdef CONFIG_80V
    ina238_init();
#else
    ina226_init();
#endif
#ifdef CONFIG_LCD
    lcd_init();
    lvgl_init();
#else
    oled_init();
#endif
    hist_data_init();
    
#ifdef CONFIG_IDF_TARGET_ESP32C3
	xTaskCreate(
	    #ifdef CONFIG_80V
        ina238_task, "ina238_task"
        #else
	    ina226_task, "ina226_task"
	    #endif
	    , 2048, NULL, 5, NULL);
    #ifndef CONFIG_LCD
	xTaskCreate(oled_task, "oled_task", 2048, NULL, 3, NULL);
    #endif
#else
    setup_timer(&mvar.ina_timer, ina226_timer_fun, 0);
    mod_timer(&mvar.ina_timer, jiffies+50);
    setup_timer(&mvar.oled_timer, oled_timer_fun, 0);
    mod_timer(&mvar.oled_timer, jiffies+50);
#endif

    key_register_fun(keyNumSet, key_handler_fun);
    key_register_fun(keyNumLeft, key_handler_fun);
    key_register_fun(keyNumRight, key_handler_fun);

#ifdef CONFIG_LCD
    lcd_view_main_init();
    lcd_view_menu_init();
    lcd_view_alert_init();
#else
    oled_view_init();
#endif
    setup_timer(&mvar.show_timer, show_timer_fun, 0);
    mod_timer(&mvar.show_timer, jiffies+100);

    setup_timer(&mvar.elec_timer, elec_timer_fun, 0);
    mod_timer(&mvar.elec_timer, jiffies+HZ);
    
    while(1){
        run_timers();
        #ifdef CONFIG_LCD
        lv_timer_handler();
        #endif
        vTaskDelay(1);
    }
}
