
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <pwm_z42.h>

// Define o valor do registrador MOD do TPM para configurar o período do PWM
#define TPM_MODULE 1000         // Define a frequência do PWM fpwm = (TPM_CLK / (TPM_MODULE * PS))

#define STACK_SIZE 1024

// Configurando um Buffer para os dados recebidos
#define TAMANHO_PACOTE 6
static uint8_t pacote[TAMANHO_PACOTE];
static uint8_t indice_pacote = 0;

// ID do aparelho
#define ID 0x01

// Variáveis globais para transferir dados para a thread
static uint8_t piscar_vermelho;
static uint8_t piscar_verde;
static uint8_t piscar_azul;
static int delay_pisca;

// Intensidade atual dos LEDs
static uint8_t nivel_vermelho;
static uint8_t nivel_verde;
static uint8_t nivel_azul;

static const struct device *uart0_dev;

K_SEM_DEFINE(piscarled, 0, 1);

static void controlar_leds(uint8_t vermelho, uint8_t verde, uint8_t azul) {

    uint16_t pwm_vermelho;
    uint16_t pwm_verde;
    uint16_t pwm_azul;

    pwm_vermelho = ((uint32_t)vermelho * TPM_MODULE) / 255;
    pwm_verde = ((uint32_t)verde * TPM_MODULE) / 255;
    pwm_azul = ((uint32_t)azul * TPM_MODULE) / 255;

    pwm_tpm_CnV(TPM2, 0, pwm_vermelho);
    pwm_tpm_CnV(TPM2, 1, pwm_verde);
    pwm_tpm_CnV(TPM0, 1, pwm_azul);
}

void piscaLed(void *p1, void *p2, void *p3) {

    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    while(1){
        k_sem_take(&piscarled, K_FOREVER);

        controlar_leds(0, 0, 0);
        k_msleep(delay_pisca);

        controlar_leds(piscar_vermelho, piscar_verde, piscar_azul);
        k_msleep(delay_pisca);

        controlar_leds(0, 0, 0);
        k_msleep(delay_pisca);
    }

}

static uint8_t calcular_checksum(uint8_t *dados) {
    uint8_t check = 0;

    for (int i = 0; i < 5; i++) {
        check ^= dados[i];
    }

    return check;
}

static void executar_acao(uint8_t *dados)
{
    switch (dados[4]) {

    case 0x01: // LIGAR
        nivel_vermelho = dados[1];
        nivel_verde = dados[2];
        nivel_azul = dados[3];

        controlar_leds(nivel_vermelho, nivel_verde, nivel_azul);
        break;

    case 0x02: // Desligar
        if(dados[1] > 0){
            nivel_vermelho = 0;
        }
        if(dados[2] > 0){
            nivel_verde = 0;
        }
        if(dados[3] > 0){
            nivel_azul = 0;
        }

        controlar_leds(nivel_vermelho, nivel_verde, nivel_azul);
        break;

    case 0x03: // Toggle
        if(dados[1] > 0){
            nivel_vermelho = (nivel_vermelho > 0) ? 0 : 255;
        }
        if(dados[2] > 0){
            nivel_verde = (nivel_verde > 0) ? 0 : 255;
        }
        if(dados[3] > 0){
            nivel_azul = (nivel_azul > 0) ? 0 : 255;
        }

        controlar_leds(nivel_vermelho, nivel_verde, nivel_azul);
        break;

    case 0x04: // Pisca 1s
        piscar_vermelho = dados[1];
        piscar_verde = dados[2];
        piscar_azul = dados[3];
        delay_pisca = 1000;
        k_sem_give(&piscarled);
        break;

    case 0x05: // Pisca 2s
        piscar_vermelho = dados[1];
        piscar_verde = dados[2];
        piscar_azul = dados[3];
        delay_pisca = 2000;
        k_sem_give(&piscarled);
        break;

    default:
        printk("Acao desconhecida!\n");
        break;
    }

}

static void uart0_cb(const struct device *dev, void *user_data) {
    uint8_t c;

    ARG_UNUSED(user_data);

    if (!uart_irq_update(dev)) {
        return;
    }

    /* Clear errors */
    uart_err_check(dev);

    while (uart_fifo_read(dev, &c, 1) == 1) {

        pacote[indice_pacote] = c;
        indice_pacote++;

        if (indice_pacote == TAMANHO_PACOTE) {

            uint8_t check = calcular_checksum(pacote);

            if (pacote[0] == ID && check == pacote[5]) {
                printk("Pacote valido!\n");
                executar_acao(pacote);
            } else {
                printk("Pacote invalido!\n");
            }

        indice_pacote = 0;

        }

    }

}

K_THREAD_DEFINE(a_tid, STACK_SIZE, piscaLed,
                NULL, NULL, NULL,
                5, 0, 0);

void main(void) {

    // Inicializa o módulo TPM2
    if (!pwm_tpm_Init(TPM2, TPM_PLLFLL, TPM_MODULE, TPM_CLK, PS_128, EDGE_PWM)) {
        printk("Erro ao inicializar TPM2!\n");
        return;
    }

    // Inicializa o canal 0 do TPM2 para o LED vermelho (PTB18)
    if (!pwm_tpm_Ch_Init(TPM2, 0, TPM_PWM_L, GPIOB, 18)) {
        printk("Erro ao configurar PWM vermelho!\n");
        return;
    }

    // Inicializa o canal 1 do TPM2 para o LED verde (PTB19)
    if (!pwm_tpm_Ch_Init(TPM2, 1, TPM_PWM_L, GPIOB, 19)) {
        printk("Erro ao configurar PWM verde!\n");
        return;
    }

    // Inicializa o módulo TPM0
    if (!pwm_tpm_Init(TPM0, TPM_PLLFLL, TPM_MODULE, TPM_CLK, PS_128, EDGE_PWM)) {
        printk("Erro ao inicializar TPM0!\n");
        return;
    }

    // Inicializa o canal 1 do TPM0 para o LED azul (PTD1)
    if (!pwm_tpm_Ch_Init(TPM0, 1, TPM_PWM_L, GPIOD, 1)) {
        printk("Erro ao configurar PWM azul!\n");
        return;
    }

    // Inicializa os LEDs desligados
    controlar_leds(0, 0, 0);

    /* Get uart0 */
    uart0_dev = DEVICE_DT_GET(DT_NODELABEL(uart0));

    if (!device_is_ready(uart0_dev)) {
        printk("uart0 não está pronta!\n");
        return;
    }

    /* Configure uart0 callback */
    uart_irq_callback_user_data_set(uart0_dev, uart0_cb, NULL);
    uart_irq_rx_enable(uart0_dev);

    while (1) {
        k_sleep(K_FOREVER);
    }
}
