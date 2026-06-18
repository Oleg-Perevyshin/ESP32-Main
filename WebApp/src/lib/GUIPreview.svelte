<!-- src/routes/ui-constructor/PreviewUI.svelte -->
<script lang="ts">
  import { onMount } from 'svelte'
  import yaml from 'js-yaml'
  import * as UI from 'poe-svelte-ui-lib'
  import { DeviceStore } from '../stores/DeviceStore'
  import { WebSocketStore } from '../stores/WebSocketStore'
  import { type IDevice, type IModule, type IReqDeviceData } from '../stores/Interfaces'
  import { t } from './locales/i18n'
  import Arrow from '../appIcons/ArrowIcon.svelte'
  import { UIAreaCols, crc32, decompressFromGzip, uint8ArrayToBase64 } from './Utils/Common'
  import DeviceIcon from '../appIcons/DeviceIcon.svelte'
  import { SvelteSet } from 'svelte/reactivity'
  import { addMessage } from '../stores/MessageStore'

  let currentDevice: IDevice | null = $derived(DeviceStore.getApiData())
  let selectedModule: IModule | null = $derived(currentDevice?.Modules[0] ?? null)
  let StatusData: { ModSN: string; Title: string; Message: string; Color: 'black' | 'red' } | null = $state(null)
  let expandedBlock: number | null = $state(null)

  const DevSN = $derived(currentDevice?.DevSN)

  let pendingChunkIndex: number | null = $state(null)
  let chunkSize: number | null = $state(null)
  let uploadError: 'start' | 'chunk' | 'timeout' | null = $state(null)
  let isUploading = $state(false)
  let currentUploadStartTime: null | number = $state(null)

  let apisFetched = $state(false)

  onMount(() => {
    /* Подписки на состояние */
    const subscriptions = {
      Device: DeviceStore.subscribe((store) => (currentDevice = store.apiData)),

      WebSocket: WebSocketStore.subscribe(async (state) => {
        /* Обновление динамических значений */
        if (state.lastResponse?.ARGUMENT === 'Data') {
          const { ModSN, Payload } = state.lastResponse.VALUE as IReqDeviceData
          if (Payload && typeof Payload === 'object') {
            console.log('INFO', 'Device Interface Page', 'Обновление динамических значений', { ModSN, updatedCount: Object.keys(Payload).length })
            if ('CFG.ModList' in Payload) {
              DeviceStore.update((current) => {
                const existingModules = current.apiData?.Modules ?? []
                const incomingModules = Payload['CFG.ModList'] as Array<IModule>

                const existingMap = new Map<string, IModule>()
                for (const mod of existingModules) {
                  existingMap.set(mod.ModSN, mod)
                }

                const updatedModules: IModule[] = incomingModules.map((incoming) => {
                  const existing = existingMap.get(incoming.ModSN)
                  if (existing)
                    return {
                      ...existing,
                      ModBusID: incoming.ModBusID,
                      ModIface: incoming.ModIface,
                      ModName: incoming.ModName,
                      ModFW: incoming.ModFW,
                      ModBindKey: incoming.ModBindKey,
                    }
                  else
                    return {
                      ModBusID: incoming.ModBusID,
                      ModIface: incoming.ModIface,
                      ModSN: incoming.ModSN,
                      ModName: incoming.ModName,
                      ModFW: incoming.ModFW,
                      ModBindKey: incoming.ModBindKey,
                    }
                })

                return {
                  ...current,
                  apiData: {
                    DevSN: current.apiData?.DevSN ?? '',
                    DevName: current.apiData?.DevName ?? '',
                    IsOnline: current.apiData?.IsOnline ?? false,
                    Modules: updatedModules,
                  },
                }
              })

              if (!apisFetched) {
                apisFetched = true
                console.log('INFO', 'Device Interface Page', 'Получен ModList, загружаем данные модулей')
                await getDevicesAPI(Payload.ModList as IModule[])
              }
            }

            const currentDynamicValues = $DeviceStore.dynamicValues
            const modulePrefix = `${ModSN}|`

            // Собираем все суффиксы (ключи после ModSN|) и определяем, какие топ-уровни требуют распаковки
            const topLevelToFlatten = new SvelteSet<string>()
            for (const key of Object.keys(currentDynamicValues)) {
              if (!key.startsWith(modulePrefix)) continue
              const suffix = key.slice(modulePrefix.length)
              if (suffix.split('-').length === 2) topLevelToFlatten.add(suffix.split('-')[0])
            }

            // Обрабатываем Payload
            for (const [topLevelKey, value] of Object.entries(Payload)) {
              const dynamicKey = `${modulePrefix}${topLevelKey}`

              if (value && typeof value === 'object' && !Array.isArray(value)) {
                if (topLevelToFlatten.has(topLevelKey)) {
                  for (const [subKey, subValue] of Object.entries(value)) {
                    const flatKey = `${dynamicKey}-${subKey}`
                    if (currentDynamicValues[flatKey] !== subValue) {
                      DeviceStore.update((store) => ({
                        ...store,
                        dynamicValues: { ...store.dynamicValues, [flatKey]: subValue as any },
                      }))
                    }
                  }
                  continue
                }
              }
              if (currentDynamicValues[dynamicKey] !== value)
                DeviceStore.update((store) => ({
                  ...store,
                  dynamicValues: { ...store.dynamicValues, [dynamicKey]: value },
                }))
            }
            // console.log($DeviceStore.dynamicValues)
          }
        }

        /* Получение статуса текущего отображаемого модуля */
        if (state.lastResponse && 'ModSN' in state.lastResponse.VALUE && state.lastResponse?.VALUE.ModSN === selectedModule?.ModSN) {
          const { ModSN, Title, Message } = state.lastResponse.VALUE as IReqDeviceData
          StatusData = { ModSN, Title, Message, Color: state.lastResponse?.HEADER === 'ER!' ? 'red' : 'black' }
        }

        /* Обработчик загрузки файла */
        if (state.lastResponse?.ARGUMENT === 'UploadStart' && 'Payload' in state.lastResponse.VALUE) {
          const { Payload } = state.lastResponse.VALUE as IReqDeviceData
          if (state.lastResponse.HEADER === 'OK!' && 'Payload' in state.lastResponse.VALUE) {
            if ('ChunkSize' in Payload && 'CurrentID' in Payload && Payload.CurrentID === currentUploadStartTime) {
              chunkSize = Payload.ChunkSize as number
            }
          }
          if (state.lastResponse.HEADER === 'ER!' && 'CurrentID' in Payload && Payload.CurrentID === currentUploadStartTime) {
            uploadError = 'start'
          }
        }
        if (state.lastResponse?.ARGUMENT === 'UploadProcess' && 'Payload' in state.lastResponse.VALUE) {
          const { Payload, ModSN } = state.lastResponse.VALUE as IReqDeviceData
          if (state.lastResponse.HEADER === 'OK!') {
            if (
              'ChunkIndex' in Payload &&
              pendingChunkIndex === Payload.ChunkIndex &&
              'CurrentID' in Payload &&
              Payload.CurrentID === currentUploadStartTime
            ) {
              pendingChunkIndex = null
            }
            Object.entries(Payload)
              .filter(([key]) => key !== 'ChunkIndex' && key !== 'CurrentID')
              .forEach(([key, value]) => {
                DeviceStore.update((store) => ({ ...store, dynamicValues: { ...store.dynamicValues, [`${ModSN}|${key}`]: value } }))
              })
          }
          if (state.lastResponse.HEADER === 'ER!' && 'CurrentID' in Payload && Payload.CurrentID === currentUploadStartTime) {
            uploadError = 'chunk'
          }
        }
      }),
    }

    /* Очистка подписок и обработчиков событий */
    return () => Object.values(subscriptions).forEach((unsubscribe) => unsubscribe())
  })

  /* Запрашиваем данные обо всех модулях в изделии из каталога */
  const getDevicesAPI = async (moduleList: IModule[]): Promise<boolean> => {
    try {
      if (!moduleList?.length) throw new Error('Список модулей пуст')
      const modulesApi: IModule[] = []
      const moduleRequests = moduleList.map(async (module) => {
        if (!module.ModBusID || !module.ModSN || !module.ModName || module.ModFW === undefined)
          throw new Error('Недостаточно данных в списке модулей')

        const CatDevID = module.ModSN.substring(0, 12)
        const moduleData: IModule = {
          DevID: CatDevID,
          Icon: '',
          VerFW: 0,
          Versions: [],
          ModIface: module.ModIface,
          ModBusID: module.ModBusID,
          ModSN: module.ModSN,
          ModName: module.ModName,
          ModFW: module.ModFW,
          ModBindKey: module.ModBindKey,
          UIBlocks: module.ModSN === DevSN ? currentDevice?.Modules[0].UIBlocks : [],
        }

        const currentLang = localStorage.getItem('AppLanguage')
        const serverURL = DeviceStore.getDynamicValue(`${DevSN}|SrvDomain`)
        const response = await fetch(`https://${serverURL}/api/catalog_service?CatalogID=${CatDevID}&Lang=${currentLang}&VerFW=${module.ModFW}`, {
          method: 'GET',
          headers: { 'Accept-Language': typeof window !== 'undefined' ? localStorage.getItem('AppLanguage') || 'ru' : 'ru' },
          credentials: 'include',
        })
        const responseData = await response.json()
        if (!responseData.catalog) {
          console.log('catalog not request')
          return moduleData
        }

        const { API } = responseData.catalog
        let parsedAPI: UI.UIComponent[] = []
        try {
          if (API) {
            const uint8Array = new Uint8Array(Object.values(API))
            const yamlText = await decompressFromGzip(uint8Array)
            const parsedData = yaml.load(yamlText)

            if (parsedData && typeof parsedData === 'object' && 'metadata' in parsedData && 'components' in parsedData) {
              const metadata = parsedData.metadata as Record<string, unknown>
              const validation = validateMetadata(metadata, CatDevID)
              if (!validation.valid) throw new Error(`Ошибка валидации метаданных API: ${module.ModSN}`)

              parsedAPI = parsedData.components as UI.UIComponent[]
            }
          } else {
            throw new Error(`API данные отсутствуют для модуля: ${module.ModSN}`)
          }
        } catch (error) {
          console.error('Ошибка парсинга YAML', error)
          throw new Error(`Ошибка обработки данных для модуля: ${module.ModSN}`)
        }

        Object.assign(moduleData, {
          DevID: responseData.catalog.CatalogID || '',
          Icon: responseData.catalog.Icon || '',
          VerFW: responseData.catalog.VerFW || 0,
          Versions: responseData.catalog.Versions,
          UIBlocks: parsedAPI,
        })
        return moduleData
      })

      const resolvedModules = await Promise.all(moduleRequests)
      modulesApi.push(...resolvedModules)
      /* Обновляем dynamicValues без потери старых */
      DeviceStore.update((store) => {
        const updatedValues = { ...store.dynamicValues }
        for (const module of modulesApi) {
          const { ModSN, UIBlocks, Versions } = module
          if (Array.isArray(UIBlocks)) {
            for (const component of UIBlocks) {
              if (component.type !== 'Accordion' && component.type !== 'Tabs' && component.type !== 'Button') {
                const key = `${ModSN}|${component.properties?.id}`
                if (!(key in updatedValues))
                  updatedValues[key] = component.type === 'Switch' || component.type === 'ProgressBar' || component.type === 'Widget' ? 0 : ''
              }
            }
            const versionKey = `${ModSN}|VerFW-S`
            updatedValues[versionKey] = (Versions || []).map((v) => ({ id: `${v}`, name: `${v}`, value: v }))
          }
        }
        return {
          ...store,
          dynamicValues: updatedValues,
          apiData: {
            ...store.apiData,
            Modules: modulesApi,
            DevSN: modulesApi[0]?.ModSN || '',
            DevName: modulesApi[0]?.ModName || '',
            IsOnline: true,
          },
        }
      })
      return true
    } catch (error) {
      console.error('Ошибка получения данных о модулях', error)
      addMessage(`ERR: Ошибка получения данных о модулях. ${error}`)
      return false
    }
  }

  const validateMetadata = (metadata: Record<string, unknown>, DevID: string): { valid: boolean; message?: string } => {
    if (!metadata || typeof metadata !== 'object') return { valid: false, message: 'Метаданные отсутствуют или имеют неверный формат' }

    // Валидация DevID
    if (typeof metadata.DevID !== 'string' || !metadata.DevID.trim() || metadata.DevID !== DevID)
      return { valid: false, message: 'DevID не соответствует запрошенному' }
    // Валидация Language
    if (typeof metadata.Language !== 'string' || !metadata.Language.trim()) return { valid: false, message: 'Language должен быть непустой строкой' }
    // Валидация VerFW
    if (typeof metadata.VerFW !== 'number' || metadata.VerFW <= 0) return { valid: false, message: 'VerFW должен быть положительным числом' }
    // Валидация Author
    if (typeof metadata.Author !== 'string' || !metadata.Author.trim()) return { valid: false, message: 'Author должен быть непустой строкой' }
    // Валидация Date (формат YYYY-MM-DD)
    if (typeof metadata.Date !== 'string' || !/^\d{4}-\d{2}-\d{2}$/.test(metadata.Date))
      return { valid: false, message: 'Date должен быть в формате YYYY-MM-DD' }

    return { valid: true }
  }

  const handleFileUpload = async (event: Event) => {
    if (isUploading) return console.log('WARN', 'Device Interface Page', 'Пропущена загрузка: уже в процессе')

    const target = event.target as HTMLInputElement
    const file = target.files?.[0]
    if (!file || !DevSN || !selectedModule?.ModSN) return console.log('WARN', 'Device Interface Page', 'Пропущена загрузка: недостаточно данных')

    if (file.name.length > 31) {
      console.log('WARN', 'Device Interface Page', 'Пропущена загрузка: имя файла слишком длинное', { name: file.name })
      return console.log('Длина имени файла должна быть не более 31 символов')
    }

    isUploading = true
    currentUploadStartTime = Date.now() % 100000

    let timeoutId: ReturnType<typeof setTimeout> | null = null

    const waitFor = async (condition: () => boolean, errorMsg: string): Promise<void> => {
      return new Promise((resolve, reject) => {
        timeoutId = setTimeout(() => {
          uploadError = 'timeout'
          reject(new Error(errorMsg))
        }, 5000)

        const check = () => {
          if (condition()) {
            if (timeoutId) clearTimeout(timeoutId)
            resolve()
          } else if (!uploadError) {
            setTimeout(check, 30)
          } else {
            if (timeoutId) clearTimeout(timeoutId)
            reject(new Error(uploadError))
          }
        }
        check()
      })
    }

    try {
      /* Отправляем UploadStart и ждём OK! с ChunkSize */
      WebSocketStore.sendPacket('SET', 'UploadStart', {
        DevSN,
        ModSN: selectedModule.ModSN,
        FileName: file.name,
        FileExtension: file.name.split('.')[1],
        FileSize: file.size,
        CurrentID: currentUploadStartTime,
      })

      await waitFor(() => chunkSize !== null || uploadError !== null, 'Таймаут ожидания UploadStart')
      if (uploadError === 'start' || (chunkSize && chunkSize < 1) || (uploadError === null && chunkSize === null)) {
        console.log('ERR', 'Device Interface Page', 'Критическая ошибка старта загрузки')
        throw new Error('Ошибка старта загрузки')
      }

      const totalChunks = Math.ceil(file.size / chunkSize!)

      /* Отправляем чанки с повторами */
      for (let index = 0; index < totalChunks; index++) {
        let retryCount = 0
        const maxRetries = 3

        while (retryCount <= maxRetries) {
          if (uploadError) throw new Error(`Ошибка при отправке чанка ${index}`)
          if (index > 0) {
            await waitFor(() => pendingChunkIndex === null || uploadError !== null, `Таймаут ожидания ACK чанка ${index - 1}`)
            if (uploadError) throw new Error(`Ошибка после ожидания ACK чанка ${index - 1}`)
          }
          const start = index * chunkSize!
          const end = Math.min(start + chunkSize!, file.size)
          const chunk = file.slice(start, end)
          const arrayBuffer = await chunk.arrayBuffer()
          pendingChunkIndex = index
          WebSocketStore.sendPacket('SET', 'UploadProcess', {
            DevSN,
            ModSN: selectedModule.ModSN,
            ChunkIndex: index,
            Data: uint8ArrayToBase64(new Uint8Array(arrayBuffer)),
            CurrentID: currentUploadStartTime,
          })
          await waitFor(() => pendingChunkIndex === null || uploadError !== null, `Таймаут ожидания ACK чанка ${index}`)

          /* Успех — выходим из цикла повторов */
          if (pendingChunkIndex === null && uploadError === null) break

          /* Если ошибка — увеличиваем счётчик */
          if (uploadError) {
            retryCount++
            if (retryCount > maxRetries) {
              console.log('ERR', 'Device Interface Page', `Чанк ${index} не удался после ${maxRetries} попыток`)
              throw new Error(`Чанк ${index} не удался после ${maxRetries} попыток`)
            }
            console.log('WARN', 'Device Interface Page', `Повторная отправка чанка ${index}`, { attempt: retryCount + 1 })
            uploadError = null
          }
        }
      }

      /* Финальный пакет */
      const fileArrayBuffer = await file.arrayBuffer()
      WebSocketStore.sendPacket('SET', 'UploadComplete', {
        DevSN,
        ModSN: selectedModule.ModSN,
        CRC32: crc32(new Uint8Array(fileArrayBuffer)),
        CurrentID: currentUploadStartTime,
      })
    } catch (error) {
      console.log('ERR', 'Device Interface Page', 'Загрузка прервана', error)
    } finally {
      isUploading = false
      chunkSize = null
      pendingChunkIndex = null
      uploadError = null
      currentUploadStartTime = null
    }
  }

  /* Обработчики для UI компонентов */
  const handleUIComponentEvent = (
    handler: UI.IUIComponentHandler | null | undefined,
    DynamicVariable: string | null,
    DynamicVariableValue: boolean | string | number | number[] | object | null,
  ) => {
    if (!handler || !handler.Header || !handler.Argument || !handler.Variables) {
      console.error('handleUIComponentEvent: Отсутствуют обязательные данные')
      return
    }

    const packetValue: Record<string, boolean | string | number | number[] | object | null> = {}
    if (handler.Value) {
      try {
        const parsedValue = JSON.parse(handler.Value)
        Object.assign(packetValue, parsedValue)
      } catch {
        console.error('Invalid JSON in handler.Value', handler.Value)
      }
    } else {
      if (!DynamicVariable) {
        console.error('handleUIComponentEvent: Отсутствуeт DynamicVariable')
        return
      }
      const [DevSN, currentVarPath] = DynamicVariable.split('|')
      const VARIABLES = Array.isArray(handler.Variables) ? handler.Variables : [handler.Variables]

      for (const varPath of VARIABLES) {
        const dynamicKey = `${DevSN}|${varPath}`
        const rawValue = varPath === currentVarPath ? DynamicVariableValue : DeviceStore.getDynamicValue(dynamicKey)

        // Определяем, является ли путь вложенным (например, "fsInfo.size")
        const parts = varPath.split('-')
        if (parts.length === 2) {
          // Вложенный: group.field → packetValue.group = { field: value }
          const [group, field] = parts
          if (!packetValue[group]) packetValue[group] = {}
          ;(packetValue[group] as Record<string, unknown>)[field] = rawValue
        } else {
          // Простой ключ
          packetValue[varPath] = rawValue
        }
        DeviceStore.setDynamicValue(dynamicKey, rawValue)
      }
    }

    /* Формируем сообщение для отправки устройству */
    if (handler.Argument !== 'NoSend') {
      WebSocketStore.sendPacket(handler.Header, handler.Argument, {
        DevSN,
        ModSN: selectedModule?.ModSN,
        Data: packetValue,
      })
    }
  }
</script>

<!-- Блок кнопок для выбора конкретного модуля в изделии -->
{#if currentDevice}
  <UI.Carousel>
    {#each currentDevice.Modules as module, index (module)}
      {@const color = selectedModule && selectedModule.ModSN === module.ModSN ? 'blue' : 'gray'}
      <div
        class="{expandedBlock === index ? 'w-140 min-w-140' : 'w-70 min-w-70'} 
        transform duration-300 h-16 flex rounded-2xl border-3 bg-(--back-color) overflow-hidden"
        role="banner"
        style="box-shadow: 0 0 5px 3px var(--{color}-color); border: 1px solid var(--{color}-color);"
        onmouseenter={(e) => (e.currentTarget.style.boxShadow = `0 0 10px 3px var(--${color}-color)`)}
        onmouseleave={(e) => (e.currentTarget.style.boxShadow = `0 0 5px 3px var(--${color}-color)`)}
      >
        <button
          class="m-1 mx-auto flex justify-between items-center w-full cursor-pointer"
          onclick={() => {
            if (DevSN) WebSocketStore.sendPacket('GET', 'ModCfg', { ClientID: DevSN, DevSN, ModSN: module.ModSN })
            selectedModule = module
          }}
        >
          <div class="mt-1 ml-1 flex h-12 w-12 shrink-0 items-center justify-center">
            {#if module.Icon}
              <img src={module.Icon} alt="Device Icon" class="h-full w-full object-cover" />
            {:else}
              <DeviceIcon class="w-9/10 h-9/10" />
            {/if}
          </div>
          <div class="mr-2 flex flex-col items-end">
            <h5 class="flex items-center whitespace-nowrap">
              {module?.ModName.slice(0, 15)}
              {#if expandedBlock === index}
                | {$t('dashboard.devfw')}: {module.ModFW}
              {/if}
            </h5>
            <p class="flex w-fit text-sm whitespace-nowrap gap-0.5">
              {#if expandedBlock === index}
                {module?.ModSN}
              {/if}
            </p>
          </div>
        </button>
        <button
          class="w-6 bg-(--blue-color) cursor-pointer [&_svg]:h-full [&_svg]:max-h-full [&_svg]:w-full {expandedBlock === index
            ? '[&_svg]:rotate-90'
            : ''}"
          onclick={() => (expandedBlock = expandedBlock === index ? null : index)}><Arrow /></button
        >
      </div>
    {:else}
      <p class="font-semibold">{$t('dashboard.notmodules')}</p>
    {/each}
  </UI.Carousel>
{/if}

<!-- Область построения UI модуля -->
<div class="my-2 h-full rounded-2xl overflow-y-auto {selectedModule && selectedModule.UIBlocks ? 'bg-(--back-color)/50' : ''}">
  {#if selectedModule && selectedModule.UIBlocks}
    <div class="grid m-2 gap-2" style="grid-template-columns: repeat({UIAreaCols}, minmax(0, 1fr))">
      {#each selectedModule.UIBlocks.filter((c) => !c.parentId) as component (component.id)}
        {@render Components(component, false)}
      {/each}
    </div>
  {/if}
</div>
<!-- Статус устройства -->
<div
  class="flex h-10 w-full items-center justify-center rounded-2xl bg-(--back-color)/70 font-mono
  {StatusData?.Color == 'red' ? 'text-red-500 font-semibold' : ''}"
>
  {StatusData?.Title}
  {StatusData?.Title && StatusData?.Message && ':'}
  {StatusData?.Message}
</div>

{#snippet Components(component: UI.UIComponent, fixedHeight: boolean)}
  <div
    class={component.type === 'Accordion' ? '' : 'flex flex-col justify-end'}
    style="grid-area: {component.position.row} / {component.position.col} / span {component.type === 'Accordion'
      ? 1
      : component.position.height} / span {component.position?.width};
            {fixedHeight
      ? `height: ${component.type === 'Accordion' ? 'auto' : component.position.height * 6 + 'rem'} !important; min-height: 6rem;`
      : component.type === 'Map'
        ? `height: ${component.position.height * 6}rem;`
        : ''}"
  >
    {#if component.type === 'Accordion'}
      <UI.Accordion {...component.properties as UI.IAccordionProps}>
        {#each (selectedModule?.UIBlocks ?? []).filter((c) => c.parentId === component.parentId + component.id) as comp, i (`${component.id}-${comp.parentId}-${i}`)}
          {@render Components(comp, !!(component.properties as UI.IAccordionProps).image)}
        {/each}
      </UI.Accordion>
    {:else if component.type === 'Tabs'}
      <UI.Tabs
        {...component.properties as UI.ITabsProps}
        {Components}
        apiArray={(selectedModule?.UIBlocks ?? []).filter((c) => c.parentId === component.parentId + component.id)}
      />
    {:else if component.type === 'Button'}
      <UI.Button
        {...component.properties as UI.IButtonProps}
        onClick={() => handleUIComponentEvent(component.eventHandler, `${selectedModule?.ModSN}|${component.properties.id}`, null)}
      />
    {:else if component.type === 'Input'}
      <UI.Input
        {...component.properties as UI.IInputProps}
        value={(() => {
          if ((component.properties as UI.IInputProps).bitMode) {
            const rangeLength = (component.properties as UI.IInputProps).range!.end - (component.properties as UI.IInputProps).range!.start + 1
            return (
              (($DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as number) &
                ((Math.pow(2, rangeLength) - 1) << (component.properties as UI.IInputProps).range!.start)) >>
              (component.properties as UI.IInputProps).range!.start
            )
          } else {
            return $DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as number | string
          }
        })()}
        onUpdate={(value) => {
          let currentValue
          if ((component.properties as UI.IInputProps).bitMode && (component.properties as UI.IInputProps).range !== undefined) {
            const rangeLength = (component.properties as UI.IInputProps).range!.end - (component.properties as UI.IInputProps).range!.start + 1
            const oldValue =
              ($DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as number) &
              ((Math.pow(2, rangeLength) - 1) << (component.properties as UI.IInputProps).range!.start)
            currentValue =
              ($DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as number) ^
              (oldValue ^ ((value as number) << (component.properties as UI.IInputProps).range!.start))
          } else currentValue = value as string | number

          handleUIComponentEvent(component.eventHandler, `${selectedModule?.ModSN}|${component.properties.id}`, currentValue)
        }}
      />
    {:else if component.type === 'Select'}
      <UI.Select
        {...component.properties as UI.ISelectProps}
        value={(() => {
          let currentValue
          const selectProps = component.properties as UI.ISelectProps
          if (selectProps.bitMode && selectProps.range) {
            const rangeLength = selectProps.range.end - selectProps.range.start + 1
            currentValue =
              (($DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${selectProps.id}`] as number) &
                ((Math.pow(2, rangeLength) - 1) << selectProps.range.start)) >>
              selectProps.range.start
          } else {
            currentValue = $DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] ?? ''
          }

          return {
            id: component.properties.id ?? '',
            name: (() => {
              const currentOption = currentValue
              const externalOptions = $DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}-S`]
              const componentOptions = (component.properties as UI.ISelectProps).options || []
              const validOptions: UI.IOption[] = Array.isArray(externalOptions) ? externalOptions : componentOptions
              const selectedOption = validOptions.find((option: UI.IOption) => option.value === currentOption)
              return selectedOption ? selectedOption.name : ''
            })(),
            value: currentValue,
          }
        })()}
        options={(() => {
          const optionKey = `${selectedModule?.ModSN}|${component.properties.id}-S`
          const externalOptions = $DeviceStore.dynamicValues[optionKey]
          if (Array.isArray(externalOptions))
            return externalOptions.map((item) => ({
              id: item.id || crypto.randomUUID(),
              name: item.name || '',
              value: item.value,
              class: item.class,
            }))

          if (Array.isArray((component.properties as UI.ISelectProps).options))
            return (component.properties as UI.ISelectProps).options?.map((opt) => ({
              id: opt.id || crypto.randomUUID(),
              name: opt.name || '',
              value: opt.value,
              class: opt.class,
            }))

          return []
        })()}
        onUpdate={(value) => {
          const dynamicKey = `${selectedModule?.ModSN}|${component.properties.id}`
          const selectProps = component.properties as UI.ISelectProps
          let currentValue
          if (selectProps.bitMode && selectProps.range) {
            const rangeLength = selectProps.range.end - selectProps.range.start + 1
            const oldValue = ($DeviceStore.dynamicValues[dynamicKey] as number) & ((Math.pow(2, rangeLength) - 1) << selectProps.range.start)
            currentValue =
              ($DeviceStore.dynamicValues[dynamicKey] as number) ^ (oldValue ^ (((value as UI.IOption).value as number) << selectProps.range.start))
          } else currentValue = (value as UI.IOption)?.value as string | number | boolean | object | number[] | null

          handleUIComponentEvent(component.eventHandler, dynamicKey, currentValue)
        }}
      />
    {:else if component.type === 'Switch'}
      <UI.Switch
        {...component.properties as UI.ISwitchProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as number}
        onChange={(value: number) => handleUIComponentEvent(component.eventHandler, `${selectedModule?.ModSN}|${component.properties.id}`, value)}
      />
    {:else if component.type === 'ColorPicker'}
      <UI.ColorPicker
        {...component.properties as UI.IColorPickerProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as number[]}
        onChange={(value: number[]) => handleUIComponentEvent(component.eventHandler, `${selectedModule?.ModSN}|${component.properties.id}`, value)}
      />
    {:else if component.type === 'Slider'}
      <UI.Slider
        {...component.properties as UI.ISliderProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as number | [number, number]}
        onUpdate={(value: number | [number, number]) =>
          handleUIComponentEvent(component.eventHandler, `${selectedModule?.ModSN}|${component.properties.id}`, value)}
      />
    {:else if component.type === 'TextField'}
      <UI.TextField {...component.properties as UI.ITextFieldProps} />
    {:else if component.type === 'ProgressBar'}
      <UI.ProgressBar
        {...component.properties as UI.IProgressBarProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as UI.IReceivingDataObject[]}
      />
    {:else if component.type === 'Graph'}
      <UI.Graph
        {...component.properties as UI.IGraphProps}
        streamingData={{ data: $DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as UI.IGraphDataObject[] }}
      />
    {:else if component.type === 'Table'}
      <UI.Table
        {...component.properties as UI.ITableProps<object>}
        body={(() => {
          const originalData = $DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as
            | Record<string, unknown>[]
            | undefined
          if (!originalData) return []
          let selectColumns: any[] = []
          ;((component.properties as UI.ITableProps<object>).header ?? []).map((col) => {
            if (typeof col.content === 'function' || !col.content) return
            selectColumns = [...selectColumns, ...col.content.filter((c) => c.type === 'select' && c.data?.key != null)]
          })
          if (selectColumns.length === 0) return originalData

          return originalData.map((row) => {
            const newRow = { ...row }
            for (const col of selectColumns) {
              const selectKey = col.data.keyCol
              const valueKey = col.data.key
              newRow[valueKey] = $DeviceStore.dynamicValues[`${selectKey ? newRow[selectKey] : DevSN}|${valueKey}`]
            }
            return newRow
          })
        })()}
        onClick={(eventHandler) => handleUIComponentEvent(eventHandler, null, null)}
      />
    {:else if component.type === 'FileAttach'}
      <UI.FileAttach {...component.properties as UI.IFileAttachProps} onChange={(event) => handleFileUpload(event)} />
    {:else if component.type === 'Map'}
      <UI.Map
        {...component.properties as UI.IMapProps}
        data={$DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as UI.IDeviceGNSS}
      />
    {:else if component.type === 'Joystick'}
      <UI.Joystick
        {...component.properties as UI.IJoystickProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as number[]}
        onUpdate={(value) => handleUIComponentEvent(component.eventHandler, `${selectedModule?.ModSN}|${component.properties.id}`, value)}
      />
    {:else if component.type === 'Widget'}
      <UI.Widget
        {...component.properties as UI.IWidgetProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModSN}|${component.properties.id}`] as number}
        onUpdate={(value) => handleUIComponentEvent(component.eventHandler, `${selectedModule?.ModSN}|${component.properties.id}`, value)}
      />
    {/if}
  </div>
{/snippet}
